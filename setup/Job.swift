// SPDX-License-Identifier: GPL-3.0-or-later
// The part that needs an administrator. The app starts itself a second time with this job, with the password that was typed on the page before.
import Foundation

struct Job: Codable {
  let container: String  // Of macOS, such as disk4
  let data: Int  // Bytes for the user's files. The other two partitions have fixed sizes
  let system, parts: String  // The finished files, and the ones in this app
  let user: String  // An owner of the disk. The password never goes into this file
  let finish: String  // The app for Recovery
  var agreed = false  // The user knows that nobody has tried this macOS yet

  #if HKTEST
  nonisolated(unsafe) static var source: Source?, sudo = "/usr/bin/sudo", bootSize = 5 * GB / 2, filesSize = 2 * GB, last = "", pause = 0.0
  #else
  static let source: Source? = nil, sudo = "/usr/bin/sudo"
  static let bootSize = Space.boot, filesSize = Space.files, pause = 2.0
  #endif
  static let record = URL(fileURLWithPath: "/Library/Application Support/Hackbook Setup/installed.json")  // Only an administrator can change it

  static func report(_ record: URL = Job.record) -> URL { record.deletingLastPathComponent().appendingPathComponent("progress") }  // "step part"
  static func made(_ record: URL = Job.record) -> Made? { (try? Data(contentsOf: record)).flatMap { try? JSONDecoder().decode(Made.self, from: $0) } }
  private static func note(_ m: Made, _ record: URL) throws {
    try FileManager.default.createDirectory(at: record.deletingLastPathComponent(), withIntermediateDirectories: true)
    try JSONEncoder().encode(m).write(to: record, options: .atomic)
  }
  // Before anything is changed: the right Mac, and all files as they should be
  private func ready(_ mac: Mac, google: Bool, progress: (Double) -> Void) throws -> Pack {
    let fm = FileManager.default, folder = URL(fileURLWithPath: parts), p = try Pack.read(folder), from = URL(fileURLWithPath: system)
    guard p.fits(mac) else { throw Problem("Hackbook does not work on this Mac yet. Nothing was changed.") }
    guard p.tried(mac) || agreed else { throw Problem("This Mac or its version of macOS has hardly been tried yet, and that was not accepted.") }
    try p.check(folder)
    let all = Double(p.google.images.reduce(0) { $0 + $1.size })
    var done = 0
    for i in p.google.images where google {
      guard try sha256(from.appendingPathComponent(i.name), progress: { progress(Double(done + $0) / all) }) == i.sum else { throw Problem("The system from Google is not complete. Try again.") }
      done += i.size
    }
    for n in [System.changes, System.first, "Image", "mac.dtb"] { guard fm.fileExists(atPath: from.appendingPathComponent(n).path) else { throw Problem("The system is not prepared.") } }
    return p
  }

  // The power can go while the partitions are made or filled. Then the next installation takes them back first
  private struct Begun: Codable { let old: [String] }
  private static func begun(_ record: URL) -> URL { record.deletingLastPathComponent().appendingPathComponent("begun.json") }
  private static let left = Problem("Setup stopped and could not remove the new partitions. Open Setup again to remove them.")
  private func takeBack(_ disk: Disk, _ record: URL) throws {
    if let m = Job.made(record) { try disk.remove(m); try FileManager.default.removeItem(at: record) }
    let file = Job.begun(record)
    guard let d = try? Data(contentsOf: file) else { return }
    if let b = try? JSONDecoder().decode(Begun.self, from: d) { try disk.takeBack(container: container, old: b.old, boot: Job.bootSize, files: Job.filesSize) }
    try FileManager.default.removeItem(at: file)
  }

  // Steps: 0 check, 1 room, 2 startup volume, 3 system
  func install(record: URL, mac: Mac, password: String, progress: @escaping (Int, Double) -> Void) throws {
    let fm = FileManager.default, folder = URL(fileURLWithPath: parts)
    guard Job.made(record)?.version == nil else { throw Problem("GooglebookOS was already installed with Setup. Remove it first.") }
    let p = try ready(mac, google: true) { progress(0, $0 / 2) }
    guard !password.isEmpty, try Startup.owner(user) else { throw Problem("This user may not change how the Mac starts. Sign in as the user who set up this Mac.") }
    let own = mac.kind?.own(mac.system) ?? true
    var source = try Job.source ?? (own ? Source.here() : Apple.source(URL(fileURLWithPath: system).appendingPathComponent(System.apple)))
    try source.check(board: mac.board, build: own ? mac.build : Apple.it.build) { progress(0, 0.5 + $0 / 2) }
    let object = try BootObject.unpack(Data(contentsOf: folder.appendingPathComponent("start.z")))
    guard let group = try Mac.plist(try run(Disk.tool, ["info", "-plist", "/"]))["APFSVolumeGroupID"] as? String else { throw Problem("Setup could not read the startup disk of macOS.") }
    let disk = try Disk.of(container: container)
    try takeBack(disk, record)
    let limits = try Mac.plist(try run(Disk.tool, ["apfs", "resizeContainer", container, "limits", "-plist"]))
    guard let now = limits["ContainerCurrentSize"] as? Int, let least = limits["MinimumSizeNoGuard"] as? Int ?? limits["MinimumSizePreferred"] as? Int else { throw Problem("macOS did not say how much space it can give.") }
    let macos = now + Mac.gap(limits) - data - Job.bootSize - Job.filesSize  // Free space behind macOS goes first, macOS gives the rest
    guard data > 0, macos >= least else { throw Problem("macOS does not have enough free space for this. Nothing was changed.") }
    progress(1, 0)
    try fm.createDirectory(at: record.deletingLastPathComponent(), withIntermediateDirectories: true)
    try JSONEncoder().encode(Begun(old: disk.parts().map(\.id))).write(to: Job.begun(record), options: .atomic)
    Thread.sleep(forTimeInterval: Job.pause)  // macOS can stand still while it makes room. The window has to say so before
    var made: Made
    do {
      made = try disk.make(container: container, macos: macos, boot: Job.bootSize, files: Job.filesSize, data: data) { try Job.note($0, record) }
    } catch {  // Partitions that macOS did not take back then are found again with the notes, so those stay until the partitions are gone
      do { try takeBack(disk, record) } catch { throw Job.left }
      throw error
    }
    try? fm.removeItem(at: Job.begun(record))
    do {
      try disk.blank(try disk.part(made.data))
      let start = try Startup.make(container: try disk.container(try disk.part(made.boot))), icon = URL(fileURLWithPath: finish + "/Contents/Resources/icon.icns")
      try start.fill(source, object: try BootObject.filled(object, files: made.files), files: made.files, macos: group, user: user, app: URL(fileURLWithPath: finish), icon: fm.fileExists(atPath: icon.path) ? icon : nil) { progress(2, $0) }
      try disk.fill(made, system: URL(fileURLWithPath: system), parts: folder, images: p.google.images.map(\.name), fresh: true) { progress(3, $0) }
      made.version = p.version
      try Job.note(made, record)
      try start.choose(user: user, password: password)  // Last, so a stop before this leaves macOS as the startup disk
    } catch {
      do { try disk.remove(made); try fm.removeItem(at: record) } catch { throw Job.left }
      throw error
    }
  }
  // Newer files of ours. The user's files stay, and Google's images only change when this app brings others
  func update(record: URL, mac: Mac, password: String, progress: @escaping (Int, Double) -> Void) throws {
    guard var m = Job.made(record) else { throw Problem("GooglebookOS is not installed.") }
    let google = FileManager.default.fileExists(atPath: system + "/system.img"), p = try ready(mac, google: google) { progress(0, $0) }
    let disk = try Disk.of(partition: m.macos)
    try disk.fill(m, system: URL(fileURLWithPath: system), parts: URL(fileURLWithPath: parts), images: google ? p.google.images.map(\.name) : [], fresh: false) { progress(3, $0) }
    let start = try Startup.of(container: disk.container(disk.part(m.boot)))
    if try start.waits() { try start.renew(app: URL(fileURLWithPath: finish), user: user, password: password) }
    m.version = p.version
    try Job.note(m, record)
  }
  static func remove(record: URL, user: String, password: String) throws {
    let m = try JSONDecoder().decode(Made.self, from: Data(contentsOf: record)), disk = try Disk.of(partition: m.macos)
    // macOS becomes the startup disk again first. Without that the Mac would look for a disk that is gone
    if let boot = try disk.parts().first(where: { $0.id == m.boot }), let now = try? Startup.chosen(), !now.isEmpty, now.hasPrefix(try disk.container(boot) + "s") {
      try Startup.bless(["--mount", "/"], user: user, password: password)
    }
    try disk.remove(m)
    try FileManager.default.removeItem(at: record)
  }

  // The second start: --disk install JOB, --disk update JOB, --disk remove USER or --disk report, with the password as the first line of its input. It prints "done" or "! reason".
  // Progress goes next to the record, because an administrator should not write where everybody can put a link
  static func main(_ a: [String], record: URL = Job.record, mac: Mac? = nil, password given: String? = nil) -> Int32 {
    do {
      let password = given ?? readLine() ?? ""
      if a.count == 2, a[0] == "install" || a[0] == "update" {
        let job = try JSONDecoder().decode(Job.self, from: Data(contentsOf: URL(fileURLWithPath: a[1]))), to = report(record)
        try FileManager.default.createDirectory(at: to.deletingLastPathComponent(), withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: to); rmdir(to.deletingLastPathComponent().path) }  // The folder goes when nothing is in it
        var last = Date.distantPast, step = -1
        let tell = { (s: Int, x: Double) in if s != step || Date().timeIntervalSince(last) > 0.2 || x >= 1 { (last, step) = (Date(), s); try? Data("\(s) \(x)".utf8).write(to: to) } }
        let mac = try mac ?? Mac.here()
        if a[0] == "install" { try job.install(record: record, mac: mac, password: password, progress: tell) } else { try job.update(record: record, mac: mac, password: password, progress: tell) }
      } else if a.count == 2, a[0] == "remove" { try remove(record: record, user: a[1], password: password) } else if a == ["report"] {
        guard let m = made(record) else { throw Problem("GooglebookOS is not installed.") }
        for d in try Disk.of(partition: m.macos).report(m) { print("=" + d.base64EncodedString()) }
      } else { throw Problem("Setup was started in a wrong way.") }
      print("done")
      return 0
    } catch {
      #if HKTEST
      last = error.localizedDescription
      #else
      print("! " + error.localizedDescription)
      #endif
      return 0  // The reason goes back as text
    }
  }
  // sudo reads one line and leaves the rest for the second start. It keeps no permission for later (-k)
  @discardableResult static func asAdministrator(_ a: [String], password: String, program: String = Bundle.main.executablePath!) throws -> [String] {
    guard !password.isEmpty, !password.contains("\n") else { throw Problem("Enter your Mac password.") }
    let out = (try? run(sudo, ["-S", "-k", "-p", "", program, "--disk"] + a, input: password + "\n" + password + "\n")) ?? Data()
    let all = String(decoding: out, as: UTF8.self).split(separator: "\n").map(String.init), text = all.last ?? ""
    if text.hasPrefix("! ") { throw Problem(String(text.dropFirst(2))) }
    guard text == "done" else { throw Wrong() }
    return all
  }
  static func allowed(_ password: String) throws {  // Is this the password of an administrator who may also change what starts?
    guard !password.isEmpty, !password.contains("\n"), (try? run(sudo, ["-S", "-k", "-p", "", "/usr/bin/true"], input: password + "\n")) != nil else { throw Wrong() }
    guard try Startup.owner(NSUserName()) else { throw Problem("This user may not change how the Mac starts. Sign in as the user who set up this Mac.") }
  }
  struct Wrong: LocalizedError { var errorDescription: String? { "The password is not right, or this user is not an administrator of this Mac." } }
}
