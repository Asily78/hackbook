// SPDX-License-Identifier: GPL-3.0-or-later
// The small startup volume beside GooglebookOS. Apple's startup needs a macOS there, so Setup copies the part that is
// needed from the macOS of this Mac: the startup files and Recovery. Nothing is downloaded, and Apple's own list says if a file is right.
// Holding the power button then opens hackbook from this volume, and that app does the last step.
import CryptoKit
import Foundation

struct Source {  // The macOS that is running
  var system = URL(fileURLWithPath: "/")
  var preboot, recovery: URL  // The folders of this macOS on its two helper volumes
  var release = [String: Any]()  // Its list of files
  var files: [(path: String, size: Int)] = []  // In preboot/restore
  var owners: URL? = nil  // The preboot folder of this macOS, when the files are those of another one
  static let image = "usr/standalone/firmware/arm64eBaseSystem.dmg"

  static func folder(_ role: String) throws -> URL {
    let info = try Mac.plist(try run(Disk.tool, ["info", "-plist", "/"]))
    guard let group = info["APFSVolumeGroupID"] as? String, UUID(uuidString: group) != nil, let c = info["APFSContainerReference"] as? String else { throw Problem("Setup could not read the startup disk of macOS.") }
    let v = try Volume.all(c).filter { $0.role == role }
    guard v.count == 1 else { throw Problem("The \(role) volume of macOS was not found.") }
    let f = try v[0].open().appendingPathComponent(group)
    guard FileManager.default.fileExists(atPath: f.path) else { throw Problem("The \(role) volume of macOS has no files for this macOS.") }
    return f
  }
  static func here() throws -> Source { Source(preboot: try folder("Preboot"), recovery: try folder("Recovery")) }

  // Compares every file with the checksums in Apple's list. A list for another Mac or another macOS is refused
  mutating func check(board: String, build: String, progress: (Double) -> Void = { _ in }) throws {
    let fm = FileManager.default, wrong = Problem("The startup files of macOS are not complete. Install the newest update of macOS and try again.")
    let from = preboot.appendingPathComponent("restore")
    guard let list = try? Mac.plist(Data(contentsOf: from.appendingPathComponent("BuildManifest.plist"))), list["ProductBuildVersion"] as? String == build,
      let all = list["BuildIdentities"] as? [[String: Any]], all.count == 1, ((all[0]["Info"] as? [String: Any])?["DeviceClass"] as? String)?.lowercased() == board.lowercased() + "ap",
      let parts = all[0]["Manifest"] as? [String: [String: Any]], !build.isEmpty
    else { throw wrong }
    release = list
    var sums = [String: [(sum: Data, kind: String?)]](), several = Set<String>()
    for p in parts.values {
      guard let i = p["Info"] as? [String: Any], let path = i["Path"] as? String else { continue }
      if i["IsFTAB"] as? Bool == true { several.insert(path) }  // One file with many parts. The list only has a sum for each part
      if let d = p["Digest"] as? Data { sums[path, default: []].append((d, i["Img4PayloadType"] as? String)) }
    }
    let names = try fm.subpathsOfDirectory(atPath: from.path).sorted()
    files = try names.compactMap { n in
      let a = try fm.attributesOfItem(atPath: from.appendingPathComponent(n).path)
      return a[.type] as? FileAttributeType == .typeRegular ? (n, a[.size] as? Int ?? 0) : nil
    }
    let base = recovery.appendingPathComponent(Source.image), size = try fm.attributesOfItem(atPath: base.path)[.size] as? Int ?? 0
    guard files.contains(where: { $0.path.hasPrefix("kernelcache.") }), files.contains(where: { $0.path == "usr/standalone/bootcaches.plist" }), let sum = (parts["BaseSystem"])?["Digest"] as? Data, size > 0 else { throw wrong }
    var done = 0
    let whole = Double(size + files.reduce(0) { $0 + (sums[$1.path] == nil || several.contains($1.path) ? 0 : $1.size) })
    for f in files where sums[f.path] != nil && !several.contains(f.path) {
      let file = from.appendingPathComponent(f.path)
      guard try sums[f.path]!.contains(where: { try Source.sum(file, kind: $0.kind) == $0.sum }) else { throw wrong }
      done += f.size
      progress(Double(done) / whole)
    }
    guard try Source.sum(base, progress: { progress(Double(done + $0) / whole) }) == sum else { throw wrong }
  }
  // Some firmware is listed under another kind than the one inside the file. Apple counts its sum with the listed one
  static func sum(_ f: URL, kind: String? = nil, progress: (Int) -> Void = { _ in }) throws -> Data {
    if let kind = kind?.utf8, kind.count == 4 {
      var d = try Data(contentsOf: f)
      if let at = d.prefix(64).range(of: Data("IM4P\u{16}\u{4}".utf8))?.upperBound, at + 4 <= d.count { d.replaceSubrange(at..<at + 4, with: kind) }
      return Data(SHA384.hash(data: d))
    }
    let h = try FileHandle(forReadingFrom: f)
    defer { try? h.close() }
    var s = SHA384(), n = 0
    while let d = try autoreleasepool(invoking: { try h.read(upToCount: 8 << 20) }), !d.isEmpty { s.update(data: d); n += d.count; progress(n) }
    return Data(s.finalize())
  }
}

struct Volume {
  let id, device, name, role: String
  static func all(_ container: String) throws -> [Volume] {
    guard let c = (try Mac.plist(try run(Disk.tool, ["apfs", "list", "-plist", container]))["Containers"] as? [[String: Any]])?.first, let v = c["Volumes"] as? [[String: Any]] else { throw Problem("macOS did not list the volumes.") }
    return try v.map {
      guard let id = $0["APFSVolumeUUID"] as? String, let d = $0["DeviceIdentifier"] as? String, let n = $0["Name"] as? String else { throw Problem("macOS did not list the volumes.") }
      return Volume(id: id, device: d, name: n, role: ($0["Roles"] as? [String])?.first ?? "")
    }
  }
  func info() throws -> [String: Any] { try Mac.plist(try run(Disk.tool, ["info", "-plist", device])) }
  func open() throws -> URL {  // Where it is mounted
    if let m = try info()["MountPoint"] as? String, !m.isEmpty { return URL(fileURLWithPath: m) }
    try run(Disk.tool, ["mount", device])
    guard let m = try info()["MountPoint"] as? String, !m.isEmpty else { throw Problem("The volume \(name) could not be opened.") }
    return URL(fileURLWithPath: m)
  }
}

struct Startup {
  let system, data, preboot, recovery: Volume
  let group: String
  static let name = "hackbook", app = "hackbook.app"
  static let version = "System/Library/CoreServices/SystemVersion.plist", hidden = "System/Library/CoreServices/SystemVersion-disabled.plist"

  // One volume is there already. It becomes the data volume and gets the other three beside it
  static func make(container: String) throws -> Startup {
    let first = try Volume.all(container)
    guard first.count == 1 else { throw Problem("The new startup partition is not empty.") }
    try run(Disk.tool, ["apfs", "changeVolumeRole", first[0].device, "D"])
    try run(Disk.tool, ["rename", first[0].device, name + " - Data"])
    try run(Disk.tool, ["apfs", "addVolume", container, "APFS", name, "-role", "S", "-groupWith", first[0].device])
    try run(Disk.tool, ["apfs", "addVolume", container, "APFS", "Preboot", "-role", "B"])
    try run(Disk.tool, ["apfs", "addVolume", container, "APFS", "Recovery", "-role", "R"])
    return try of(container: container)
  }
  static func of(container: String) throws -> Startup {
    let v = try Volume.all(container)
    func one(_ role: String) throws -> Volume {
      let x = v.filter { $0.role == role }
      guard x.count == 1 else { throw Problem("The startup partition has other volumes than expected.") }
      return x[0]
    }
    let s = Startup(system: try one("System"), data: try one("Data"), preboot: try one("Preboot"), recovery: try one("Recovery"), group: try one("Data").id)
    guard v.count == 4, try s.system.info()["APFSVolumeGroupID"] as? String == s.group else { throw Problem("The startup partition has other volumes than expected.") }
    return s
  }

  struct Plan: Codable, Equatable { let group, system, macos, files, user, name, sum: String }  // What the app in Recovery reads. No password

  // Copies macOS's startup files and our app. The object starts our loader from the partition with the files
  func fill(_ from: Source, object: Data, files: String, macos: String, user: String, app: URL, icon: URL?, progress: (Double) -> Void) throws {
    let fm = FileManager.default
    let s = try system.open(), d = try data.open(), p = try preboot.open().appendingPathComponent(group), r = try recovery.open().appendingPathComponent(group)
    func write(_ x: Data, _ to: URL) throws {
      try fm.createDirectory(at: to.deletingLastPathComponent(), withIntermediateDirectories: true)
      try x.write(to: to)
      guard try Data(contentsOf: to) == x else { throw Problem("A file did not arrive complete on the startup volume.") }
    }
    try fm.createDirectory(at: d.appendingPathComponent("private/var/db/dslocal"), withIntermediateDirectories: true)
    let base = from.recovery.appendingPathComponent(Source.image)
    let whole = Double(max(1, from.files.reduce(0) { $0 + $1.size } + (try fm.attributesOfItem(atPath: base.path)[.size] as? Int ?? 0)))
    var done = 0
    for f in from.files {
      let to = p.appendingPathComponent("restore/" + f.path)
      try fm.createDirectory(at: to.deletingLastPathComponent(), withIntermediateDirectories: true)
      try Disk.copy(from.preboot.appendingPathComponent("restore/" + f.path), to) { progress(Double(done + $0) / whole) }
      done += f.size
    }
    for (n, target) in try links(from.preboot.appendingPathComponent("restore")) { try fm.createSymbolicLink(atPath: p.appendingPathComponent("restore/" + n).path, withDestinationPath: target) }
    let to = r.appendingPathComponent(Source.image)
    try fm.createDirectory(at: to.deletingLastPathComponent(), withIntermediateDirectories: true)
    try Disk.copy(base, to) { progress(Double(done + $0) / whole) }

    // Who may allow the change in Recovery
    let owners = "var/db/AdminUserRecoveryInfo.plist", mine = p.appendingPathComponent(owners)
    try write(try Data(contentsOf: (from.owners ?? from.preboot).appendingPathComponent(owners)), mine)
    try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: mine.path)

    for n in ["usr/standalone/bootcaches.plist", "System/Library/CoreServices/PlatformSupport.plist", Startup.version] { try write(try Data(contentsOf: from.system.appendingPathComponent(n)), s.appendingPathComponent(n)) }
    try fm.createSymbolicLink(atPath: s.appendingPathComponent("restore").path, withDestinationPath: p.appendingPathComponent("restore").path)
    if let icon {
      try write(try Data(contentsOf: icon), s.appendingPathComponent(".VolumeIcon.icns"))
      var flags = [UInt8](repeating: 0, count: 32)
      flags[8] = 4  // This volume has its own icon
      guard setxattr(s.path, "com.apple.FinderInfo", flags, 32, 0, 0) == 0 else { throw Problem("The startup volume did not take its icon.") }
    }
    var yes: UInt32 = 1  // Since macOS 27 a volume that does not say it can start is not offered
    #if HKTEST
    let skip = geteuid() != 0  // Only an administrator can set it, and the tests are none
    #else
    let skip = false
    #endif
    guard skip || (fsctl(s.path, 0xc004_4a57, &yes, 0) == 0 && yes == 1) else { throw Problem("The startup volume could not be made ready to start.") }

    try fm.copyItem(at: app, to: s.appendingPathComponent(Startup.app))
    let ours = s.appendingPathComponent("hackbook")
    try write(object, ours.appendingPathComponent("start.macho"))
    let plan = Plan(group: group, system: system.id, macos: macos, files: files, user: user, name: Startup.fullName(user), sum: SHA256.hash(data: object).map { String(format: "%02x", $0) }.joined())
    let e = PropertyListEncoder()
    e.outputFormat = .xml
    try write(try e.encode(plan), ours.appendingPathComponent("plan.plist"))
    progress(1)
  }
  private func links(_ f: URL) throws -> [(String, String)] {
    let fm = FileManager.default
    return try fm.subpathsOfDirectory(atPath: f.path).filter { try fm.attributesOfItem(atPath: f.appendingPathComponent($0).path)[.type] as? FileAttributeType == .typeSymbolicLink }
      .map { ($0, try fm.destinationOfSymbolicLink(atPath: f.appendingPathComponent($0).path)) }
  }

  // Holding the power button opens the Recovery of the disk that is chosen for startup, so it must be this one.
  // Then the volume says it is an installer: without a version, and with the name of the app that has to open
  func choose(user: String, password: String) throws {
    let s = try system.open(), fm = FileManager.default
    if fm.fileExists(atPath: s.appendingPathComponent(Startup.hidden).path) { try fm.moveItem(at: s.appendingPathComponent(Startup.hidden), to: s.appendingPathComponent(Startup.version)) }
    try Startup.bless(["--device", "/dev/" + system.device], user: user, password: password)
    let e = PropertyListEncoder()
    e.outputFormat = .xml
    try e.encode(["AppName": Startup.app, "ProductBuildVersion": "00A191", "ProductVersion": "12.1"]).write(to: s.appendingPathComponent(".IAPhysicalMedia"))
    try fm.moveItem(at: s.appendingPathComponent(Startup.version), to: s.appendingPathComponent(Startup.hidden))
    sync()
  }
  // Is the step in Recovery still to do?
  func waits() throws -> Bool { !FileManager.default.fileExists(atPath: try system.open().appendingPathComponent("hackbook/finished").path) }
  // Then an update also brings the newer app for it, and the power button opens it again
  func renew(app: URL, user: String, password: String) throws {
    let s = try system.open(), fm = FileManager.default, to = s.appendingPathComponent(Startup.app), new = s.appendingPathComponent("hackbook/new.app"), old = s.appendingPathComponent("hackbook/old.app")
    guard fm.fileExists(atPath: s.appendingPathComponent("hackbook/plan.plist").path) else { throw Problem("The startup volume is not complete. Delete GooglebookOS here and install it again.") }
    if try system.info()["WritableVolume"] as? Bool != true { try run("/sbin/mount", Startup.writable + [s.path]) }
    for f in [new, old] where fm.fileExists(atPath: f.path) { try fm.removeItem(at: f) }
    try fm.copyItem(at: app, to: new)
    for f in try fm.subpathsOfDirectory(atPath: app.path) where !fm.contentsEqual(atPath: app.appendingPathComponent(f).path, andPath: new.appendingPathComponent(f).path) { throw Problem("A file did not arrive complete on the startup volume.") }
    if fm.fileExists(atPath: to.path) { try fm.moveItem(at: to, to: old) }
    try fm.moveItem(at: new, to: to)
    try? fm.removeItem(at: old)
    try choose(user: user, password: password)
  }
  #if HKTEST
  nonisolated(unsafe) static var tool = "/usr/sbin/bless"
  static let writable = ["-u", "-o", "rw,noowners"]  // The tests are no administrator
  #else
  static let tool = "/usr/sbin/bless", writable = ["-u", "-w"]
  #endif
  static func bless(_ target: [String], user: String, password: String) throws {
    do { try run(tool, ["--setBoot"] + target + ["--user", user, "--stdinpass"], input: password) } catch { throw Problem("macOS did not accept the new startup disk. Check the internet connection and try again.") }
  }
  static func chosen() throws -> String {  // Such as disk4s1s1
    String(decoding: try run(tool, ["--info", "--getBoot"]), as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines).replacingOccurrences(of: "/dev/", with: "")
  }

  static func fullName(_ user: String) -> String { getpwnam(user).map { String(cString: $0.pointee.pw_gecos) } ?? user }

  // Only an owner of the disk may change what starts. The first user of a Mac is one
  // macOS sometimes does not answer when others ask at the same time
  private static func account(_ user: String) throws -> Data {
    for _ in 0..<4 {
      if let d = try? run("/usr/bin/dscl", [".", "-read", "/Users/" + user, "GeneratedUID"]) { return d }
      try Task.checkCancellation()
      usleep(300_000)
    }
    return try run("/usr/bin/dscl", [".", "-read", "/Users/" + user, "GeneratedUID"])
  }
  static func owner(_ user: String) throws -> Bool {
    guard let id = String(decoding: try account(user), as: UTF8.self).split(separator: " ").last?.trimmingCharacters(in: .whitespacesAndNewlines),
      let all = try Mac.plist(try run(Disk.tool, ["apfs", "listUsers", "-plist", "/"]))["Users"] as? [[String: Any]]
    else { return false }
    return all.contains { $0["APFSCryptoUserUUID"] as? String == id && $0["VolumeOwner"] as? Bool == true }
  }
}

// The boot object finds the loader with a small block inside it: a mark, a version, the partition, the file, and a checksum
enum BootObject {
  static let mark = Data("AURORA-S1-CFG01\0".utf8)
  static func unpack(_ d: Data) throws -> Data { try (d as NSData).decompressed(using: .zlib) as Data }
  static func filled(_ object: Data, files: String) throws -> Data {
    guard UUID(uuidString: files) != nil, let at = object.range(of: mark), object.range(of: mark, in: at.upperBound..<object.endIndex) == nil, at.upperBound + 244 <= object.endIndex, object[at.upperBound..<at.upperBound + 4].elementsEqual([1, 0, 0, 0])
    else { throw Problem("The startup file in Setup is damaged.") }
    var b = [UInt8](repeating: 0, count: 240), out = object
    b[0] = 1
    b.replaceSubrange(8..<44, with: Array(files.lowercased().utf8))
    let f = Array((";" + Disk.start).utf8)
    b.replaceSubrange(48..<48 + f.count, with: f)
    out.replaceSubrange(at.upperBound..<at.upperBound + 244, with: b + withUnsafeBytes(of: crc(b).littleEndian, Array.init))
    return out
  }
  static func crc(_ b: [UInt8]) -> UInt32 {
    var c = ~UInt32(0)
    for x in b { c ^= UInt32(x); for _ in 0..<8 { c = c >> 1 ^ (c & 1 == 1 ? 0xedb8_8320 : 0) } }
    return ~c
  }
}
