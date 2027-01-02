// SPDX-License-Identifier: GPL-3.0-or-later
// Makes the three partitions and removes them again.
// A partition is known only by its unique ID. Names and numbers are looked up again before every step.
import CryptoKit
import Foundation

struct Made: Codable, Equatable { let macos, boot, files, data: String; var version: String? = nil }  // Unique IDs, and what was installed

struct Disk {
  struct Part: Equatable { let id, device, kind: String; let size: Int }
  let whole: String  // Such as disk0
  static let tool = "/usr/sbin/diskutil"

  // The disk that holds a macOS container such as disk4
  static func of(container: String) throws -> Disk {
    let p = try Mac.plist(try run(tool, ["info", "-plist", container]))
    guard let stores = p["APFSPhysicalStores"] as? [[String: Any]], stores.count == 1, let s = stores[0]["APFSPhysicalStore"] as? String,
      let whole = try Mac.plist(try run(tool, ["info", "-plist", s]))["ParentWholeDisk"] as? String
    else { throw Problem("Setup could not find the disk of macOS.") }
    return Disk(whole: whole)
  }
  static func of(partition id: String) throws -> Disk {
    guard let all = try Mac.plist(try run(tool, ["list", "-plist"]))["WholeDisks"] as? [String] else { throw Problem("macOS did not list the disks.") }
    let found = all.map { Disk(whole: $0) }.filter { d in (try? d.parts().contains { $0.id == id }) == true }
    guard found.count == 1 else { throw Problem("The disk with GooglebookOS was not found.") }
    return found[0]
  }
  func parts() throws -> [Part] {
    let p = try Mac.plist(try run(Disk.tool, ["list", "-plist", whole]))
    guard let d = (p["AllDisksAndPartitions"] as? [[String: Any]])?.first(where: { $0["DeviceIdentifier"] as? String == whole }), d["Content"] as? String == "GUID_partition_scheme",
      let all = d["Partitions"] as? [[String: Any]]
    else { throw Problem("macOS did not list the partitions.") }
    let out = try all.map { x -> Part in
      guard let id = x["DiskUUID"] as? String, UUID(uuidString: id) != nil, let dev = x["DeviceIdentifier"] as? String, let kind = x["Content"] as? String, let size = x["Size"] as? Int else { throw Problem("macOS did not list the partitions.") }
      return Part(id: id, device: dev, kind: kind, size: size)
    }
    guard Set(out.map(\.id)).count == out.count else { throw Problem("Two partitions have the same ID. Setup cannot tell them apart.") }
    return out
  }
  func part(_ id: String) throws -> Part {
    guard let p = try parts().first(where: { $0.id == id }) else { throw Problem("A partition is missing. Nothing was changed.") }
    return p
  }
  func container(_ p: Part) throws -> String {
    guard let c = try Mac.plist(try run(Disk.tool, ["info", "-plist", p.device]))["APFSContainerReference"] as? String else { throw Problem("Setup could not read a partition.") }
    return c
  }

  // Takes space from macOS. The user's files get a partition without a file system: Android makes its own at the first start.
  // diskutil cannot make such a one together with the others, so it follows in a second step
  static let linux = "0FC63DAF-8483-4772-8E79-3D69D8477DE4"
  func make(container: String, macos: Int, boot: Int, files: Int, data: Int, record: (Made) throws -> Void) throws -> Made {
    var old = try parts()
    func macOS() throws -> Part? { try old.first { try $0.kind == "Apple_APFS" && self.container($0) == container } }
    guard var store = try macOS(), macos > 0, data > 0, boot > 0, files > 0 else { throw Problem("There is not enough space.") }
    let all = macos + boot + files + data
    if all > store.size {  // Free space behind macOS: macOS takes it for a moment, and the new partitions come out of the whole
      guard all <= store.size + Mac.gap(try Mac.plist(try run(Disk.tool, ["apfs", "resizeContainer", container, "limits", "-plist"]))) else { throw Problem("There is not enough space.") }
      var said = ""
      do { try run(Disk.tool, ["apfs", "resizeContainer", container, "0"]) { said += $0 + "\n" } } catch { throw said.contains("-69716") ? Disk.unsound : error }
      let was = old
      old = try parts()
      guard let s = try macOS(), s.id == store.id, all <= s.size, old.map(\.id) == was.map(\.id) else { throw Disk.strange }
      store = s
    }
    func new() throws -> [Part] { try parts().filter { p in !old.contains { $0.id == p.id } } }
    do {
      var said = ""
      do {
        try run(Disk.tool, ["apfs", "resizeContainer", container, "\(macos)b", "APFS", "HACKBOOT", "\(boot)b", "FAT32", "HACKBOOK", "\(files)b", "free", "none", "0b"]) { said += $0 + "\n" }
      } catch { throw said.contains("-69716") ? Disk.unsound : error }  // macOS checks its own disk first
      guard let f = try new().last else { throw Disk.strange }
      try run(Disk.tool, ["addPartition", f.device, "%\(Disk.linux)%", "%noformat%", "0"])
      for p in try new() where p.kind == "Apple_Boot" { try run(Disk.tool, ["eraseVolume", "free", "none", p.device]) }  // macOS adds one that nobody needs
      let now = try parts(), n = try new()
      guard n.count == 3, n.map(\.kind) == ["Apple_APFS", "Microsoft Basic Data", "Linux Filesystem"], abs(n[0].size - boot) < 16_000_000, abs(n[1].size - files) < 64_000_000, n[2].size > data - 400_000_000,
        now.firstIndex(of: n[0]) == now.firstIndex(where: { $0.id == store.id })! + 1, old.allSatisfy({ o in o.id == store.id || now.contains(o) })
      else { throw Disk.strange }
      #if HKTEST
      if Disk.stuck > 0 { throw Disk.strange }
      #endif
      let made = Made(macos: store.id, boot: n[0].id, files: n[1].id, data: n[2].id)
      try record(made)
      return made
    } catch {
      try? remove(try new().map(\.id), macos: store.id)  // Only what this call made
      throw error
    }
  }
  static let unsound = Problem("macOS found an error on its own disk and made no room. Nothing was changed. Start the Mac in Recovery, open Disk Utility and run First Aid on Macintosh HD - Data and on its container. Then try again.")
  static let strange = Problem("macOS made other partitions than expected. Setup removed them again.")

  // Android only makes a new file system where nothing is. What another system left there has to go
  func blank(_ p: Part) throws {
    guard p.kind == "Linux Filesystem" else { throw Problem("A partition is not the expected one. Nothing was changed.") }
    let f = try FileHandle(forUpdating: URL(fileURLWithPath: "/dev/r" + p.device)), zero = Data(count: 1 << 20)
    defer { try? f.close() }
    for at in [0, (p.size - (4 << 20)) & ~4095] {
      try f.seek(toOffset: UInt64(at))
      for _ in 0..<(at == 0 ? 16 : 3) { try f.write(contentsOf: zero) }
    }
    try f.seek(toOffset: 0)
    guard try f.read(upToCount: 1 << 20) == zero else { throw Problem("The new partition could not be prepared.") }
  }
  // Copies the system. FAT has no safe way to replace a file, so a new one is complete before it gets its name,
  // and the start file comes last
  static let folder = "hackbook", start = "m1n1/aura.bin", log = "headless/aura.log"
  static let large = 64 << 20, small = 4 << 20, journal = 16 << 20, update = 192 << 20, mark = Data("HACKBOOK-OWN".utf8)
  func fill(_ m: Made, system: URL, parts: URL, images: [String], fresh: Bool, progress: (Double) -> Void) throws {
    let fm = FileManager.default, p = try part(m.files)
    guard p.kind == "Microsoft Basic Data", try part(m.data).kind == "Linux Filesystem" else { throw Problem("A partition is not the expected one. Nothing was changed.") }
    let v = try open(p), to = v.appendingPathComponent(Disk.folder), names = images + [System.changes, "Image", "mac.dtb", System.first]
    let object = try Disk.object(parts: parts, files: m.files, data: m.data, tree: Data(contentsOf: system.appendingPathComponent("mac.dtb")))
    try Data().write(to: v.appendingPathComponent(".metadata_never_index"))
    try fm.createDirectory(at: to, withIntermediateDirectories: true)
    let sizes = try names.map { try fm.attributesOfItem(atPath: system.appendingPathComponent($0).path)[.size] as? Int ?? 0 }, all = Double(max(1, sizes.reduce(0, +)))
    var done = 0
    func put(_ f: URL, _ write: (URL) throws -> Void) throws {
      let new = f.appendingPathExtension("new")
      try? fm.removeItem(at: new)
      try write(new)
      guard rename(new.path, f.path) == 0 else { throw Problem("A file could not be written on the new partition.") }
    }
    func put(_ f: URL, _ d: Data) throws {
      try put(f) { n in
        guard fm.createFile(atPath: n.path, contents: d), try Data(contentsOf: n) == d else { throw Problem("A file did not arrive complete on the new partition.") }
      }
    }
    for (n, size) in zip(names, sizes) {
      try put(to.appendingPathComponent(n)) { new in try Disk.copy(system.appendingPathComponent(n), new) { progress(Double(done + $0) / all) } }
      done += size
    }
    if fresh {  // What Android writes at its start. The marks tell our first program that the files are its own
      func marked(_ size: Int, _ at: Int) -> Data { var d = Data(count: size); d.replaceSubrange(at..<at + Disk.mark.count, with: Disk.mark); return d }
      try put(to.appendingPathComponent("misc.img"), marked(Disk.small, 4064))
      try put(to.appendingPathComponent("journal.img"), marked(Disk.journal, 2048))
      let empty = try BootObject.unpack(Data(contentsOf: parts.appendingPathComponent("metadata.z")))
      guard empty.count == Disk.large, empty.number(1080, 2) == 0xef53 else { throw Problem("Setup is damaged. Download it again.") }
      try put(to.appendingPathComponent("metadata.img"), empty)
      try fm.createDirectory(at: v.appendingPathComponent("headless"), withIntermediateDirectories: true)
      try put(v.appendingPathComponent(Disk.log), Data(repeating: 32, count: 65536))  // The loader writes over it what it did
    }
    // Two places for updates that the app My Mac installs. What Setup brings is newer, so what was in them goes
    for f in ["update-a.img", "update-b.img"].map(to.appendingPathComponent) {
      if try fm.fileExists(atPath: f.path) && fm.attributesOfItem(atPath: f.path)[.size] as? Int == Disk.update {
        let h = try FileHandle(forWritingTo: f)
        defer { try? h.close() }
        try h.seek(toOffset: UInt64(Disk.update - 4096)); try h.write(contentsOf: Data(count: 4096)); try h.synchronize()
      } else { try put(f, Data(count: Disk.update)) }
    }
    try fm.createDirectory(at: v.appendingPathComponent("m1n1"), withIntermediateDirectories: true)
    try put(v.appendingPathComponent(Disk.start), object)
    for f in (fm.enumerator(at: v, includingPropertiesForKeys: nil)?.allObjects as? [URL] ?? []) where f.lastPathComponent.hasPrefix("._") { try? fm.removeItem(at: f) }
    sync()
    _ = try? run(Disk.tool, ["unmount", p.device])
    progress(1)
  }
  // The loader, and behind it what it has to start
  static func object(parts: URL, files: String, data: String, tree: Data = Data()) throws -> Data {
    let loader = try Data(contentsOf: parts.appendingPathComponent("stage2.bin"))
    var words = try String(contentsOf: parts.appendingPathComponent("cmdline"), encoding: .utf8).trimmingCharacters(in: .whitespacesAndNewlines) + " own.data=" + data.lowercased()
    // Android looks for the microphones on the first sound card. The older ones have a driver of their own
    if ["apple,aop-audio", "apple,t6030-aop-audio", "apple,t6041-aop-audio", "apple,t8140-aop-audio"].contains(where: { tree.range(of: Data(($0 + "\0").utf8)) != nil }) { words = words.replacingOccurrences(of: "snd.slots=snd_soc_t8152_aop_audio,", with: "snd.slots=snd_soc_aop,") }
    // A serial number of its own for each Hackbook, not the Mac's: it comes from the random name of the data partition, so updates keep it
    let nobody = "androidboot.serialno=HACKBOOK", serial = "HB" + hex(SHA256.hash(data: Data(("hackbook-serial-v1 " + data.lowercased()).utf8))).prefix(12).uppercased()
    guard words.contains(nobody) else { throw Problem("Setup is damaged. Download it again.") }
    words = words.replacingOccurrences(of: nobody, with: "androidboot.serialno=" + serial)
    guard loader.suffix(8) == Data("STACKBOT".utf8), words.utf8.count < 1000, !words.contains("\n") else { throw Problem("Setup is damaged. Download it again.") }
    return loader + Data("boot=\(files);\(["Image", "mac.dtb", System.first].map { folder + "/" + $0 }.joined(separator: ";"))\nchosen.bootargs=\(words)\n".utf8)
  }
  // What the last start said: the loader, and the first program and Android
  func report(_ m: Made) throws -> [Data] {
    let p = try part(m.files), v = try open(p)
    defer { _ = try? run(Disk.tool, ["unmount", p.device]) }
    return [Disk.log, Disk.folder + "/journal.img"].map { n in
      var d = (try? Data(contentsOf: v.appendingPathComponent(n))) ?? Data()
      if let r = d.range(of: Disk.mark) { d.removeSubrange(r) }
      let text = Data(d.filter { $0 != 0 })
      return Data(Disk.clean(String(decoding: text, as: UTF8.self)).trimmingCharacters(in: .whitespacesAndNewlines).utf8)
    }
  }
  // A report may end up on the internet. What names a person, a network or this Mac goes, as far as it can be recognised
  static func clean(_ report: String) -> String {
    let rules: [(String, String)] = [
      (#"(?i)(\b[a-z_]*ssid\b\s*[=:]?\s*)"[^"\n]*""#, "$1(name)"),
      (#"(?i)(\b[a-z_]*ssid\s*[=:]\s*)(?!\(name\))[^\s,;"}\])]+"#, "$1(name)"),
      (#"(?i)(?<![.\w])(serial(?:no|[ _-]?number)?\s*[=:]\s*)"?[\w-]{6,}"?"#, "$1(serial)"),
      (#"(?i)(?:(?<![\w:])|(?<=[a-z_]{3}:)|(?<=\bid:))[0-9a-f]{2}(?::[0-9a-fx]{2}){5}(?![\w:])"#, "(address)"),  // Also right behind a word, as in bd_addr:
      (#"(?i)(?<![\w:.])(?:2[0-9a-f]{3}|3[0-9a-f]{3}|fe80|f[cd][0-9a-f]{2})(?::[0-9a-f]{0,4}){2,7}(?![\w:])"#, "(address)"),
      (#"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}(?![\w.])"#, "(mail)"),
    ]
    let numbers = (#"(?<![\w.])(?:\d{1,3}\.){3}\d{1,3}(?![\w.])"#, "(address)")  // The versions of firmware look the same
    func all(_ s: String, _ r: (String, String)) -> String { s.replacingOccurrences(of: r.0, with: r.1, options: .regularExpression) }
    return rules.reduce(report, all).split(separator: "\n", omittingEmptySubsequences: false).map { l in
      let line = String(l)
      return line.range(of: #"(?i)firmware|version|\bfw\b|kernel|build"#, options: .regularExpression) == nil ? all(line, numbers) : line
    }.joined(separator: "\n")
  }
  func remove(_ m: Made) throws { try remove([m.data, m.files, m.boot], macos: m.macos) }

  // After a stop before there was a record: what is new right behind macOS and looks like ours. Anything else stays
  func takeBack(container: String, old: [String], boot: Int, files: Int) throws {
    let all = try parts()
    guard let at = try all.firstIndex(where: { try $0.kind == "Apple_APFS" && self.container($0) == container }), old.contains(all[at].id) else { return }
    var ours = [String]()
    for p in all[(at + 1)...] {
      let like = p.kind == "Apple_APFS" ? abs(p.size - boot) < 16_000_000 : p.kind == "Microsoft Basic Data" ? abs(p.size - files) < 64_000_000 : ["Linux Filesystem", "Apple_Boot"].contains(p.kind)
      guard !old.contains(p.id), like, ours.count < 4 else { break }
      ours.append(p.id)
    }
    guard !ours.isEmpty else { try? grow(all[at].id); return }  // Nothing is lost when macOS keeps its size for now
    try remove(ours.reversed(), macos: all[at].id)
  }

  // Also finishes a removal that stopped halfway
  private func remove(_ ids: [String], macos: String) throws {
    guard !ids.contains(macos) else { throw Problem("The record of the installation is damaged.") }
    _ = try part(macos)
    #if HKTEST
    if Disk.stuck > 0 { Disk.stuck -= 1; throw Problem("diskutil is busy") }
    #endif
    for id in ids {
      guard let p = try parts().first(where: { $0.id == id }) else { continue }
      if p.kind == "Apple_APFS" { try run(Disk.tool, ["apfs", "deleteContainer", try container(p)]) } else { try run(Disk.tool, ["eraseVolume", "free", "none", p.device]) }
      guard try !parts().contains(where: { $0.id == id }) else { throw Problem("A partition could not be removed.") }
    }
    for left in [2, 1, 0] {  // A busy Mac refuses this now and then, and takes it a moment later
      do { return try grow(macos) } catch let e as Problem { if left == 0 { throw e } }
      Thread.sleep(forTimeInterval: 3)
    }
  }
  #if HKTEST
  static var busy = 0, stuck = 0
  #endif
  private func grow(_ macos: String) throws {
    #if HKTEST
    if Disk.busy > 0 { Disk.busy -= 1; throw Problem("diskutil is busy") }
    #endif
    let c = try container(try part(macos)), l = try Mac.plist(try run(Disk.tool, ["apfs", "resizeContainer", c, "limits", "-plist"]))
    guard let now = l["ContainerCurrentSize"] as? Int, let most = l["MaximumSize"] as? Int else { throw Problem("macOS did not say how much space it can take back.") }
    if now < most { try run(Disk.tool, ["apfs", "resizeContainer", c, "0"]) }  // macOS calls it an error when there is nothing to take
  }

  func open(_ p: Part) throws -> URL {
    try run(Disk.tool, ["mount", p.device])
    guard let path = try Mac.plist(try run(Disk.tool, ["info", "-plist", p.device]))["MountPoint"] as? String, !path.isEmpty else { throw Problem("A partition could not be opened.") }
    return URL(fileURLWithPath: path)
  }

  static func copy(_ a: URL, _ b: URL, _ progress: (Int) -> Void) throws {
    FileManager.default.createFile(atPath: b.path, contents: nil)
    let x = try FileHandle(forReadingFrom: a), y = try FileHandle(forUpdating: b)
    defer { try? x.close(); try? y.close() }
    _ = fcntl(y.fileDescriptor, F_NOCACHE, 1)  // Reads come from the disk, not from memory
    var n = 0
    while let d = try autoreleasepool(invoking: { try x.read(upToCount: 8 << 20) }), !d.isEmpty {
      try Task.checkCancellation()
      try y.write(contentsOf: d)
      n += d.count
      progress(n / 2)
    }
    try y.synchronize()
    try x.seek(toOffset: 0); try y.seek(toOffset: 0)
    let size = n
    n = 0
    while let d = try autoreleasepool(invoking: { try x.read(upToCount: 8 << 20) }), !d.isEmpty {
      guard try autoreleasepool(invoking: { try y.read(upToCount: d.count) }) == d else { throw Problem("A file did not arrive complete on the new partition.") }
      n += d.count
      progress((size + n) / 2)
    }
  }
}
