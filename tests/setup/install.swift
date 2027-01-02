// SPDX-License-Identifier: GPL-3.0-or-later
// The whole installation on a disk image, never on a real disk. install NEW_FOLDER PARTS APP FINISH partitions|refusals|all, or vm SYSTEM
// The parts are independent, so they can run at the same time
// macOS is a small stand-in. The real one is only read. With "vm" the image stays, with the real system in it
import CryptoKit
import Foundation

var checks = 0, device = ""
func detach() { if !device.isEmpty { _ = try? run("/usr/bin/hdiutil", ["detach", device, "-force"]) } }
func check(_ ok: Bool, _ what: String = "", line: Int = #line) { checks += 1; if !ok { print("FAIL line \(line) \(what)"); detach(); exit(1) } }
func why(_ f: () throws -> Void) -> String { do { try f(); return "" } catch { return error.localizedDescription } }

@main struct Test {
  static func main() {
    do { try test() } catch { print("FAIL", error.localizedDescription); detach(); exit(1) }
    detach()
  }
  static func test() throws {
    let a = CommandLine.arguments, fm = FileManager.default, work = URL(fileURLWithPath: a[1]), from = URL(fileURLWithPath: a[2]), app = URL(fileURLWithPath: a[3])
    try fm.createDirectory(at: work, withIntermediateDirectories: false)
    let here = try Mac.here(), user = NSUserName()
    var real = try Source.here(), last = 0.0, rising = true
    try real.check(board: here.board, build: here.build) { rising = rising && $0 >= last; last = $0 }
    check(rising && last == 1 && real.files.count > 50, "the files of this macOS")
    check(why { try real.check(board: "J999", build: here.build) } != "" && why { try real.check(board: here.board, build: "1A1") } != "")
    check(try Startup.owner(user) && !Startup.owner("nobody"))
    let total = real.files.reduce(0) { $0 + $1.size } + (try fm.attributesOfItem(atPath: real.recovery.appendingPathComponent(Source.image).path)[.size] as! Int)
    check(total < Space.boot * 2 / 3, "\(total)")
    let old = work.appendingPathComponent("macos")
    Job.source = try standIn(old, build: "1A1")
    Startup.tool = try pretend(work)
    let asked = work.appendingPathComponent("asked"), no = work.appendingPathComponent("no")

    // The real parts, with small images in the place of Google's
    let parts = work.appendingPathComponent("parts"), system = work.appendingPathComponent("system")
    try fm.createDirectory(at: parts, withIntermediateDirectories: true)
    try fm.createDirectory(at: system, withIntermediateDirectories: true)
    let p0 = try Pack.read(from)
    for n in p0.files.keys { try fm.copyItem(at: from.appendingPathComponent(n), to: parts.appendingPathComponent(n)) }
    var content = [String: Data]()
    if a[5] == "vm" { return try vm(work, p0, URL(fileURLWithPath: a[6]), app) }
    for n in p0.google.images.map(\.name) + [System.changes, System.first, "Image", "mac.dtb"] { content[n] = Data((0..<40).map { _ in UInt8.random(in: 0...255) }) + Data(n.utf8) + Data(repeating: 5, count: 9 << 20); try content[n]!.write(to: system.appendingPathComponent(n)) }
    func pack(_ version: String) throws {
      let g = Google(url: "https://localhost/", size: 0, need: 0, images: p0.google.images.map { .init(name: $0.name, offset: 0, size: content[$0.name]!.count, sum: hex(SHA256.hash(data: content[$0.name]!))) })
      try JSONEncoder().encode(Pack(boards: ["J813", "J815", "J704"], tried: ["J813", "J815"], builds: ["1A1"], version: version, files: p0.files, google: g)).write(to: parts.appendingPathComponent("pack.json"))
    }
    try pack("1")

    // A disk like the one of a Mac: something in front, macOS, and Recovery behind it
    let raw = work.appendingPathComponent("mac.raw"), note = work.appendingPathComponent("made.json"), file = work.appendingPathComponent("job.json")
    fm.createFile(atPath: raw.path, contents: nil)
    let f = try FileHandle(forWritingTo: raw); try f.truncate(atOffset: UInt64(24 * GB)); try f.close()
    let p = try Mac.plist(try run("/usr/bin/hdiutil", ["attach", "-nomount", "-plist", "-imagekey", "diskimage-class=CRawDiskImage", raw.path]))
    device = ((p["system-entities"] as! [[String: Any]]).first { ["", "GUID_partition_scheme"].contains($0["content-hint"] as? String ?? "") }!["dev-entry"] as! String).replacingOccurrences(of: "/dev/", with: "")
    let i = try Mac.plist(try run(Disk.tool, ["info", "-plist", device]))
    check(i["BusProtocol"] as? String == "Disk Image" && i["WholeDisk"] as? Bool == true, "not a disk image")
    let beside = a[5] == "beside" ? ["ExFAT", "HKTESTWIN", "1g", "APFS", "HKTESTBOOT", "1g", "FAT32", "HKTESTDATA", "1g"] : []  // Another system already lives next to macOS
    let gap = a[5] == "gap" ? ["free", "none", "10g"] : []  // The user has made room before
    try run(Disk.tool, ["partitionDisk", device, "GPT", "APFS", "HKTESTMAC", gap.isEmpty ? "17g" : "7g"] + gap + beside + ["APFS", "HKTESTREC", "R"])
    let disk = Disk(whole: device), first = try disk.parts(), container = try disk.container(first.first { $0.kind == "Apple_APFS" }!)
    check(try Disk.of(container: container).whole == device)
    let data = 6 * GB, sizes = (boot: Job.bootSize, files: Job.filesSize)

    let part = a[5]
    if part == "gap" {
      let l = try Mac.plist(try run(Disk.tool, ["apfs", "resizeContainer", container, "limits", "-plist"])), room = Mac.gap(l), was = first.first { $0.kind == "Apple_APFS" }!
      check(abs(room - 10 * GB) < GB / 2, "free space \(room)")
      func make(_ macos: Int, _ data: Int) throws -> Made { try disk.make(container: container, macos: macos, boot: sizes.boot, files: sizes.files, data: data) { _ in } }
      check(why { _ = try make(was.size, room) } != "", "more than there is")
      check(try disk.parts() == first, "a refusal changes nothing")
      for less in [0, 2 * GB] {  // Only the free space, and more than that
        let macos = was.size - less, m = try make(macos, room + less - sizes.boot - sizes.files), now = try disk.parts()
        check(abs(now.first { $0.id == was.id }!.size - macos) < 16_000_000, "macOS has \(now.first { $0.id == was.id }!.size)")
        check(now.filter { x in ![was.id, m.boot, m.files, m.data].contains(x.id) }.elementsEqual(first.filter { $0.id != was.id }) { $0.id == $1.id && $0.size == $1.size }, "the others stay")
        try disk.remove(m)
        check(try disk.parts().map(\.id) == first.map(\.id), "removed")
        try run(Disk.tool, ["apfs", "resizeContainer", container, "\(was.size)b"])
      }
      var x = Mac(); (x.current, x.minimum, x.gap) = (400 * GB, 399 * GB, 80 * GB)
      check(Space(x).most == 64 && Space(x).missing == 0, "80 GB free, macOS is full: \(Space(x).most)")
      x.gap = 20 * GB; check(!Space(x).fits && Space(x).missing > 0)
      (x.minimum, x.gap) = (300 * GB, 0); check(Space(x).most == 64, "no free space: \(Space(x).most)")
      return print("PASS \(checks) checks, \(part)")
    }
    if part == "partitions" || part == "beside" {  // Refusals leave the disk as it was
    func make(_ data: Int = data, container c: String? = nil, record: (Made) throws -> Void = { _ in }) throws -> Made { try disk.make(container: c ?? container, macos: 3 * GB, boot: sizes.boot, files: sizes.files, data: data, record: record) }
    check(why { _ = try make(15 * GB) } != "" && why { _ = try make(0) } != "" && why { _ = try make(container: "disk999") } != "")
    check(why { _ = try make { _ in throw Problem("no room for the record") } } == "no room for the record")
    func back() throws -> Bool {  // macOS may also take the small gap that was behind it. Every other partition stays exactly as it was
      try disk.parts().elementsEqual(first) { now, was in
        now == was || now.id == was.id && now.device == was.device && now.kind == was.kind && was.kind == "Apple_APFS" && was.device == first.first { $0.kind == "Apple_APFS" }!.device && (0..<(2 << 20)).contains(now.size - was.size)
      }
    }
    check(try back(), "back after a failure")
    for left in 1...2 {  // Also after a removal that stopped
      let m = try make()
      if left == 1 { try run(Disk.tool, ["eraseVolume", "free", "none", try disk.part(m.data).device]) }
      check(why { try disk.remove(Made(macos: m.macos, boot: m.macos, files: m.files, data: m.data)) } != "" && why { try disk.remove(Made(macos: "x", boot: m.boot, files: m.files, data: m.data)) } != "", "a damaged record")
      try disk.remove(m)
      try disk.remove(m)  // Nothing left to do
      check(try back(), "half removed \(left)")
    }

    return print("PASS \(checks) checks, \(part)")
    }

    var mac = Mac(), agreed = false
    (mac.board, mac.build, mac.system) = ("J813", "1A1", "27.3")
    let secret = "Şifre 'a\" $b"
    func job(_ data: Int = data) throws { try JSONEncoder().encode(Job(container: container, data: data, system: system.path, parts: parts.path, user: user, finish: app.path, agreed: agreed)).write(to: file) }
    func start(_ what: String = "install") { Job.last = ""; _ = Job.main([what, file.path], record: note, mac: mac, password: secret) }
    func untouched(_ what: String, _ reason: String) throws { check(try Job.last.contains(reason) && disk.parts() == first && !fm.fileExists(atPath: note.path) && !fm.fileExists(atPath: asked.path), what + ": " + Job.last) }
    try job()
    if part == "refusals" {
    try job(15 * GB); start(); try untouched("too large", "enough free space")
    try job()
    for b in ["J814", "J999", ""] { mac.board = b; start(); try untouched("a Mac without support", "does not work on this Mac") }
    mac.board = "J704"; start(); try untouched("a Mac nobody has tried, not agreed", "hardly been tried")
    mac.board = "J813"
    mac.build = "1A2"; start(); try untouched("another macOS", "hardly been tried")
    agreed = true; try job(); start(); try untouched("another macOS, agreed, but the list is for the first one", "startup files of macOS")
    agreed = false; try job(); mac.build = "1A1"
    for (f, reason) in [(old.appendingPathComponent("preboot/restore/Firmware/dcp.im4p"), "startup files of macOS"), (old.appendingPathComponent("recovery/" + Source.image), "startup files of macOS"), (system.appendingPathComponent("vendor.img"), "is not complete"), (parts.appendingPathComponent("stage2.bin"), "Setup is damaged"), (parts.appendingPathComponent("metadata.z"), "Setup is damaged")] {
      let good = try Data(contentsOf: f)
      var bad = good; bad[good.count / 2] ^= 1
      try bad.write(to: f); start(); try untouched("damaged " + f.lastPathComponent, reason); try good.write(to: f)
    }
    // The power went while the partitions were made, and while they were filled
    let begun = note.deletingLastPathComponent().appendingPathComponent("begun.json"), ids = first.map(\.id)
    for left in 0...2 {
      try fm.createDirectory(at: note.deletingLastPathComponent(), withIntermediateDirectories: true)
      if left < 2 { try JSONEncoder().encode(["old": ids]).write(to: begun) }
      let m = try disk.make(container: container, macos: 3 * GB, boot: sizes.boot, files: sizes.files, data: data) { if left == 2 { try JSONEncoder().encode($0).write(to: note) } }
      if left == 1 { try run(Disk.tool, ["eraseVolume", "free", "none", try disk.part(m.data).device]) }
      Disk.busy = left  // The Mac takes the space back at the first, second or third time
      try put("", no); start(); try fm.removeItem(at: no)
      check(try Job.last.contains("new startup disk") && Disk.busy == 0 && disk.parts().map(\.id) == ids && !fm.fileExists(atPath: note.path) && !fm.fileExists(atPath: begun.path), "stopped \(left): " + Job.last)
    }
    // The partitions could not be made, and not be taken back either
    Disk.stuck = 2; start()
    check(try Job.last.contains("Open Setup again") && disk.parts().count == ids.count + 3 && fm.fileExists(atPath: begun.path) && !fm.fileExists(atPath: note.path), "stuck: " + Job.last)
    try put("", no); start(); try fm.removeItem(at: no)
    check(try Job.last.contains("new startup disk") && disk.parts().map(\.id) == ids && !fm.fileExists(atPath: begun.path), "after stuck: " + Job.last)
    try put("", no); start(); try untouched("the very last command fails", "new startup disk"); try fm.removeItem(at: no)
    return print("PASS \(checks) checks, refusals")
    }

    start()
    check(Job.last == "", Job.last)
    let m = try JSONDecoder().decode(Made.self, from: Data(contentsOf: note)), all = try disk.parts()
    check(m.version == "1" && all.count == first.count + 3 && all.first == first.first && all.last == first.last, "\(all.map(\.kind))")
    start(); check(try disk.parts() == all, "a second installation is refused")
    let s = try Startup.of(container: disk.container(disk.part(m.boot)))
    let sys = try s.system.open(), pre = try s.preboot.open().appendingPathComponent(s.group), rec = try s.recovery.open().appendingPathComponent(s.group)
    check(s.system.name == "hackbook" && s.data.name == "hackbook - Data" && s.system.id != s.group)
    check(fm.contentsEqual(atPath: old.appendingPathComponent("preboot/restore").path, andPath: pre.appendingPathComponent("restore").path) && fm.contentsEqual(atPath: old.appendingPathComponent("recovery").path, andPath: rec.path))
    check(try Data(contentsOf: pre.appendingPathComponent("var/db/AdminUserRecoveryInfo.plist")) == Data("owners".utf8))
    check(!fm.fileExists(atPath: sys.appendingPathComponent(Startup.version).path) && fm.fileExists(atPath: sys.appendingPathComponent(Startup.hidden).path) && fm.contentsEqual(atPath: app.path, andPath: sys.appendingPathComponent(Startup.app).path))
    let started = try Data(contentsOf: sys.appendingPathComponent("hackbook/start.macho")), plan = try PropertyListDecoder().decode(Startup.Plan.self, from: Data(contentsOf: sys.appendingPathComponent("hackbook/plan.plist")))
    check(plan.sum == hex(SHA256.hash(data: started)) && plan.files == m.files && plan.system == s.system.id && plan.group == s.group && plan.user == user)
    let at = started.range(of: BootObject.mark)!.upperBound
    check(started[(at + 8)..<(at + 44)] == Data(m.files.lowercased().utf8) && started[(at + 48)..<(at + 62)] == Data(";m1n1/aura.bin".utf8), "what the first stage starts")
    check(try String(contentsOf: asked, encoding: .utf8).hasSuffix("--setBoot --device /dev/\(s.system.device) --user \(user) --stdinpass\n\(secret)\n"), "bless")
    check(!(try fm.subpathsOfDirectory(atPath: work.path).contains { n in ["json", "plist", "log"].contains((n as NSString).pathExtension) && (try? Data(contentsOf: work.appendingPathComponent(n)).range(of: Data(secret.utf8))) != nil }), "the password was written")
    check(why { try run(a[4], [sys.path, "look"]) } == "", "the app for Recovery")

    // The files partition
    func files() throws -> URL { try disk.open(disk.part(m.files)) }
    var v = try files()
    func same(_ what: String) throws { for (n, d) in content { check(try Data(contentsOf: v.appendingPathComponent("hackbook/" + n)) == d, what + " " + n) } }
    try same("copied")
    let loader = try Data(contentsOf: parts.appendingPathComponent("stage2.bin")), object = try Data(contentsOf: v.appendingPathComponent(Disk.start)), words = String(decoding: object.dropFirst(loader.count), as: UTF8.self)
    check(object.starts(with: loader) && words.hasPrefix("boot=\(m.files);hackbook/Image;hackbook/mac.dtb;hackbook/first.img\nchosen.bootargs=") && words.hasSuffix(" own.data=\(m.data.lowercased())\n"), words)
    let own = words.components(separatedBy: "androidboot.serialno=").last!.prefix { $0 != " " }
    check(own.count == 14 && own.hasPrefix("HB") && own != "HACKBOOK", "its own serial number")
    check(try Disk.object(parts: parts, files: m.files, data: m.data.uppercased()) == object && Disk.object(parts: parts, files: m.files, data: m.files) != object, "the same number after an update, another one elsewhere")
    for (tree, card) in [("apple,t8142-aop-audio\0", "snd_soc_t8152_aop_audio"), ("apple,t8112-aop-audio\0apple,aop-audio\0", "snd_soc_aop"), ("apple,t6041-aop-audio\0", "snd_soc_aop"), ("", "snd_soc_t8152_aop_audio")] {
      check(try Disk.object(parts: parts, files: m.files, data: m.data, tree: Data(tree.utf8)).range(of: Data(" snd.slots=\(card),snd_soc_macaudio,snd_aloop ".utf8)) != nil, "the first sound card, " + tree)
    }
    var journal: URL { v.appendingPathComponent("hackbook/journal.img") }  // The place of the volume can change
    var log: URL { v.appendingPathComponent(Disk.log) }
    check(try Data(contentsOf: journal).count == Disk.journal && Data(contentsOf: journal)[2048..<2060] == Disk.mark && Data(contentsOf: v.appendingPathComponent("hackbook/misc.img"))[4064..<4076] == Disk.mark && Data(contentsOf: log).count == 65536)
    check(try !fm.subpathsOfDirectory(atPath: v.path).contains { $0.hasSuffix(".new") || $0.contains("/._") }, "something stayed")
    check(try disk.report(m).allSatisfy(\.isEmpty), "an empty report")
    // The last start wrote something
    v = try files()
    var j = try Data(contentsOf: journal); j.replaceSubrange(4096..<4101, with: Data("hello".utf8)); try j.write(to: journal)
    try (Data("loader\n".utf8) + Data(repeating: 32, count: 65529)).write(to: log)
    check(try disk.report(m).map { String(decoding: $0, as: UTF8.self) } == ["loader", "hello"], "report")
    check(Disk.clean("wifi: SSID: \"My Home\", BSSID=aa:bb:cc:dd:ee:ff ssid=Home2 at 192.168.1.20 and fe80::1a2b:3c4d")
      == "wifi: SSID: (name), BSSID=(name) ssid=(name) at (address) and (address)", "a report without names and addresses")
    check(Disk.clean("serialno=HB0011223344 a@b.example.com 11:22:33:44:55:66") == "serialno=(serial) (mail) (address)", "a report without numbers")
    check(Disk.clean("bd_addr:11:22:33:44:55:66, id:11:22:33:44:55:66") == "bd_addr:(address), id:(address)", "a report without the addresses behind a word")
    let kept = "6,318,42469,-;platform 420000000.ane: pci 0000:01:00.0 android::hardware::Foo\nfirmware 1.2.3.4 at 12:34:56 HID 0019:05AC:035B.0005\n38812c000.serial: ttydc0 at MMIO32"
    check(Disk.clean(kept) == kept, "a report keeps the rest")

    // Newer files of ours. Nothing of the user or of Android changes
    let linux = try FileHandle(forUpdating: URL(fileURLWithPath: "/dev/r" + disk.part(m.data).device)), mine = Data(repeating: 9, count: 4096)
    check(try linux.read(upToCount: 1 << 20) == Data(count: 1 << 20), "blank")
    try linux.seek(toOffset: 0); try linux.write(contentsOf: mine); try linux.close()
    for n in [System.changes, "Image"] { content[n] = Data("newer \(n)".utf8); try content[n]!.write(to: system.appendingPathComponent(n)) }
    for n in p0.google.images.map(\.name) { try fm.moveItem(at: system.appendingPathComponent(n), to: work.appendingPathComponent(n)) }
    v = try files()
    let place = v.appendingPathComponent("hackbook/update-b.img"), noted = try FileHandle(forUpdating: place)
    check(try fm.attributesOfItem(atPath: place.path)[.size] as? Int == Disk.update, "a place for updates")
    try noted.seek(toOffset: UInt64(Disk.update - 4096)); try noted.write(contentsOf: Data("HACKBOOK-UPDATE 1".utf8)); try noted.close()
    // The last step was not done yet, and its app is an old one. macOS opens the volume to read only
    try Data("old".utf8).write(to: sys.appendingPathComponent(Startup.app + "/Contents/old"))
    try run(Disk.tool, ["unmount", s.system.device]); try run(Disk.tool, ["mount", "readOnly", s.system.device])
    check(try s.system.info()["WritableVolume"] as? Bool == false && s.waits(), "to read only")
    try pack("2"); start("update")
    let now = try s.system.open()
    check(fm.contentsEqual(atPath: app.path, andPath: now.appendingPathComponent(Startup.app).path) && !fm.fileExists(atPath: now.appendingPathComponent("hackbook/new.app").path) && !fm.fileExists(atPath: now.appendingPathComponent("hackbook/old.app").path), "the newer app for Recovery \(Job.last)")
    check(fm.fileExists(atPath: now.appendingPathComponent(Startup.hidden).path) && !fm.fileExists(atPath: now.appendingPathComponent(Startup.version).path) && fm.fileExists(atPath: now.appendingPathComponent(".IAPhysicalMedia").path), "Recovery opens it again")
    check(try String(contentsOf: asked, encoding: .utf8).components(separatedBy: "--setBoot --device").count == 3, "chosen again")
    try Data("1".utf8).write(to: now.appendingPathComponent("hackbook/finished")); try Data("old".utf8).write(to: now.appendingPathComponent(Startup.app + "/Contents/old"))
    start("update"); check(try String(contentsOf: asked, encoding: .utf8).components(separatedBy: "--setBoot --device").count == 3 && fm.fileExists(atPath: now.appendingPathComponent(Startup.app + "/Contents/old").path), "nothing more to do in Recovery")
    v = try files()
    check(try Data(contentsOf: v.appendingPathComponent("hackbook/update-b.img")) == Data(count: Disk.update), "the update from the app is gone")
    try same("updated")
    check(try Job.made(note)?.version == "2" && Data(contentsOf: journal) == j && disk.parts() == all, "update")
    let again = try FileHandle(forReadingFrom: URL(fileURLWithPath: "/dev/r" + disk.part(m.data).device)); check(try again.read(upToCount: 4096) == mine, "the user's files"); try again.close()

    // Removing: macOS is chosen first. If that fails, nothing is removed
    if part == "keep" { try fm.removeItem(at: system); print("PASS \(checks) checks, kept"); return }
    try put("", no); _ = Job.main(["remove", user], record: note, password: secret); check(try disk.parts() == all && fm.fileExists(atPath: note.path), "stays"); try fm.removeItem(at: no)
    _ = Job.main(["remove", user], record: note, password: secret)
    check(try disk.parts() == first && !fm.fileExists(atPath: note.path) && String(contentsOf: asked, encoding: .utf8).contains("--setBoot --mount / --user \(user) --stdinpass"), "removed")

    // The second start through sudo, here one that only pretends
    let sudo = work.appendingPathComponent("sudo"), us = work.appendingPathComponent("us")
    try put("#!/bin/sh\n[ \"$*\" = \"-S -k -p  \(us.path) --disk remove \(user)\" ] || exit 9\nread -r x\n[ \"$x\" = good ] || exit 1\nshift 4; exec \"$@\"\n", sudo)
    try put("#!/bin/sh\nread -r x\n[ \"$x\" = good ] && cat '\(work.path)/say'\n", us)
    for u in [sudo, us] { try fm.setAttributes([.posixPermissions: 0o755], ofItemAtPath: u.path) }
    Job.sudo = sudo.path
    func ask(_ password: String, _ answer: String) throws -> String { try put(answer, work.appendingPathComponent("say")); return why { try Job.asAdministrator(["remove", user], password: password, program: us.path) } }
    check(try ask("good", "done\n") == "" && ask("good", "x\n! No space\n") == "No space" && ask("bad", "done\n").contains("password is not right") && ask("", "done\n") != "" && ask("good", "").contains("not right"))
    print("PASS \(checks) checks. Startup files of this Mac: \(total / 1_000_000) MB")
  }

  // A disk for the virtual machine, installed like on a Mac
  static func vm(_ work: URL, _ p: Pack, _ system: URL, _ app: URL) throws {
    let fm = FileManager.default, parts = work.appendingPathComponent("parts"), raw = work.appendingPathComponent("mac.raw"), note = work.appendingPathComponent("made.json"), file = work.appendingPathComponent("job.json")
    try JSONEncoder().encode(Pack(boards: p.boards, builds: ["1A1"], version: p.version, files: p.files, google: p.google)).write(to: parts.appendingPathComponent("pack.json"))
    fm.createFile(atPath: raw.path, contents: nil)
    let f = try FileHandle(forWritingTo: raw); try f.truncate(atOffset: UInt64(40 * GB)); try f.close()
    let i = try Mac.plist(try run("/usr/bin/hdiutil", ["attach", "-nomount", "-plist", "-imagekey", "diskimage-class=CRawDiskImage", raw.path]))
    device = ((i["system-entities"] as! [[String: Any]])[0]["dev-entry"] as! String).replacingOccurrences(of: "/dev/", with: "")
    check(try Mac.plist(try run(Disk.tool, ["info", "-plist", device]))["BusProtocol"] as? String == "Disk Image", "not a disk image")
    try run(Disk.tool, ["partitionDisk", device, "GPT", "APFS", "HKTESTMAC", "36g", "APFS", "HKTESTREC", "R"])
    let disk = Disk(whole: device)
    Job.filesSize = Space.files
    try JSONEncoder().encode(Job(container: disk.container(disk.parts().first { $0.kind == "Apple_APFS" }!), data: 20 * GB, system: system.path, parts: parts.path, user: NSUserName(), finish: app.path)).write(to: file)
    var mac = Mac()
    (mac.board, mac.build, mac.system) = ("J813", "1A1", "27.3")
    _ = Job.main(["install", file.path], record: note, mac: mac, password: "x")
    check(Job.last == "", Job.last)
    let m = try JSONDecoder().decode(Made.self, from: Data(contentsOf: note)), v = try disk.open(disk.part(m.files))
    let object = try Data(contentsOf: v.appendingPathComponent(Disk.start)), at = object.range(of: Data("chosen.bootargs=".utf8))!.upperBound
    try object.write(to: work.appendingPathComponent("start.bin"))
    try object[at...].write(to: work.appendingPathComponent("words"))
    let free = try fm.attributesOfFileSystem(forPath: v.path)[.systemFreeSize] as! Int
    let largest = try ["product.img", "system.img"].map { try fm.attributesOfItem(atPath: system.appendingPathComponent($0).path)[.size] as? Int ?? 0 }.max()!
    check(Int(free) > largest + 100_000_000, "a later version of the largest file fits beside the old one")
    print("PASS. Free on the files partition: \(free / 1_000_000) MB")
  }
}
