// SPDX-License-Identifier: GPL-3.0-or-later
// The system as Setup makes it, on this Mac and as the user. system PARTS TOOLS WORK [google.zip]. Changes nothing outside of WORK
import Foundation

@main struct Test {
  static var checks = 0
  static func check(_ ok: Bool, _ what: String, line: Int = #line) { checks += 1; if !ok { print("FAIL line \(line) \(what)"); exit(1) } }
  static func why(_ f: () throws -> Void) -> String { do { try f(); return "" } catch { return error.localizedDescription } }
  static func main() throws {
    let a = CommandLine.arguments, fm = FileManager.default
    if a[1] == "--speaker-values" { exit(Values.main(Array(a.dropFirst(2)))) }
    let parts = URL(fileURLWithPath: a[1]), work = URL(fileURLWithPath: a[3]), pack = try Pack.read(parts), mac = try Mac.here()
    try fm.createDirectory(at: work, withIntermediateDirectories: true)
    check(pack.fits(mac) && pack.tried(mac), "this Mac")

    // A download that stops, goes on, and one that is gone
    let g = pack.google, few = work.appendingPathComponent("few"), part = 3 << 20
    func small(_ need: Int, _ size: Int, _ url: String) -> Google { Google(url: url, size: size, need: need, images: g.images) }
    try? fm.removeItem(at: few)
    var last = 0
    try Download.get(small(part, g.size, g.url), to: few) { last = $0 }
    check(last == part, "progress")
    try Download.get(small(2 * part, g.size, g.url), to: few) { _ in }
    try Download.get(small(part, g.size, g.url), to: few) { _ in check(false, "nothing left to do") }
    if a.count > 4 { let f = try FileHandle(forReadingFrom: URL(fileURLWithPath: a[4])); check(try f.read(upToCount: 2 * part) == Data(contentsOf: few), "the two halves") }
    check(why { try Download.get(small(3 * part, g.size + 1, g.url), to: few) { _ in } }.contains("Google changed"), "another file")
    check(why { try Download.get(small(3 * part, g.size, g.url + "x"), to: few) { _ in } }.contains("Google changed"), "gone")
    check(why { try Download.get(small(3 * part, g.size, "https://127.0.0.1:9/x"), to: few) { _ in } }.contains("connection"), "no network")
    guard a.count > 4 else { return print("PASS \(checks) checks, without the system") }

    let s = System(folder: work.appendingPathComponent("system"), parts: parts, tools: URL(fileURLWithPath: a[2]), pack: pack)
    try? fm.removeItem(at: s.folder)
    try fm.createDirectory(at: s.folder, withIntermediateDirectories: true)
    // Damaged archives
    try (Data(contentsOf: few) + Data(count: 1 << 20)).write(to: s.zip)
    check(why { try s.unpack { _ in } }.contains("damaged"), "damaged")
    try Data("PK".utf8).write(to: s.zip)
    check(why { try s.unpack { _ in } }.contains("damaged"), "short")
    try fm.removeItem(at: s.zip)
    try fm.copyItem(at: URL(fileURLWithPath: a[4]), to: s.zip)

    let preboot = try Source.folder("Preboot")
    var steps = [Int](), began = Date()
    try s.make(mac: mac, preboot: preboot) { n, x in check(x >= 0 && x <= 1, "\(x)"); if steps.last != n { print("step", n, String(format: "%.0f s", Date().timeIntervalSince(began))); began = Date(); steps.append(n) } }
    check(!fm.fileExists(atPath: s.zip.path), "the archive is gone")
    check(try s.images(), "images")
    let left = try fm.contentsOfDirectory(atPath: s.folder.path).sorted()
    check(left == ["Image", "changes.img", "first.img", "mac.dtb", "product.img", "system.img", "system_ext.img", "vendor", "vendor.img"], "\(left)")
    // An update without Google's images makes the same files
    let old = try ["changes.img", "first.img"].map { try sha256(s.folder.appendingPathComponent($0)) }
    let keep = work.appendingPathComponent("vendor.img")
    try fm.moveItem(at: s.folder.appendingPathComponent("vendor.img"), to: keep)
    check(s.light, "light")
    let one = s.kept.appendingPathComponent(pack.google.images[0].sum.prefix(12) + "/lib64/libwifi-hal.so"), away = work.appendingPathComponent("one")
    try fm.moveItem(at: one, to: away)
    check(!s.light, "not light without one of the files")
    try fm.moveItem(at: away, to: one)
    try s.ours(mac: mac, preboot: preboot) { _ in }
    check(try old == ["changes.img", "first.img"].map { try sha256(s.folder.appendingPathComponent($0)) }, "the same again")
    try fm.moveItem(at: keep, to: s.folder.appendingPathComponent("vendor.img"))

    // The other models, with the files of this Mac
    for k in Kind.all where pack.boards.contains(k.board) { check(fm.fileExists(atPath: parts.appendingPathComponent(k.tree).path), k.name) }
    check(Set(pack.boards).isSubset(of: Kind.all.map(\.board)) && Set(Kind.all.map(\.board)).count == Kind.all.count, "the boards")
    for k in Kind.all {
      var m = mac
      m.board = k.board
      for (v, known) in [("27.1", false), ("27.2", true), ("27.2.1", true), ("27.3.1", false)] { m.system = v; check(pack.fits(m) == pack.boards.contains(k.board) && k.own(v) == (known || k.m5 || k.board == "J804"), k.name + " " + v) }
      for v in ["26.6", "28.0", "2", ""] { m.system = v; check(!pack.fits(m), k.name + " " + v) }
    }
    check(Kind.all.filter(\.m5).count == 10 && Kind.all.count == 60, "the kinds")
    let radio = try Broadcom("linosa").files()
    for e in [".bin", ".clm_blob", ".txcap_blob", ".sig", "-WLMT-a-4.9.txt", "-WLMT-u-4.9.txt"] { check(radio["brcm/brcmfmac4388c2-pcie.apple,linosa" + e] != nil, e) }
    for e in ["a.bin", "a.ptb", "u.bin", "u.ptb"] { check(radio["brcm/brcmbt4388c2-apple,linosa-" + e] != nil, e) }
    for k in Kind.all {
      guard case .broadcom(let island?) = k.radio else { continue }
      let all = try Broadcom(island).files(), bases = all.keys.filter { $0.hasSuffix(".clm_blob") }.map { String($0.dropLast(9)) }
      check(!bases.isEmpty, k.name)
      for base in bases {
        let chip = base.dropFirst("brcm/brcmfmac".count).prefix { $0 != "-" }, old = chip < "4388"
        check([".bin", ".txcap_blob"].allSatisfy { all[base + $0] != nil } && (all[base + ".sig"] != nil) == !old && all.keys.contains { $0.hasPrefix(base + "-") && $0.hasSuffix(".txt") }, k.name + " " + chip)
        for end in [".bin", ".ptb"] { if !all.keys.contains(where: { $0.hasPrefix("brcm/brcmbt\(chip)-apple,\(island)-") && $0.hasSuffix(end) }) { print("no Bluetooth", end, k.name, chip) } }
      }
      if all.keys.first(where: { $0.hasPrefix("brcm/brcmbt") && $0.hasSuffix(".bin") }) == nil { check(false, k.name + " Bluetooth") }
    }
    check(Broadcom(board: "J623", nil) == nil && Broadcom(board: "J623", "guam").map { [$0.island, $0.name] } == ["guam", "j623"], "a board without a name")
    check(why { _ = try Broadcom("nowhere").files() } != "", "no such radio")
    check(try String(decoding: Broadcom.settings(Data("a =1\n\nb=2=3\r\nx\n".utf8)), as: UTF8.self) == "a=1\nb=2=3\n", "settings")
    var pro = mac
    pro.board = "J704"
    check(pack.fits(pro) && !pack.tried(pro) && !pack.known(pro) && pack.known(mac), "a Mac that nobody has tried")
    let second = System(folder: work.appendingPathComponent("pro"), parts: parts, tools: URL(fileURLWithPath: a[2]), pack: pack)
    try? fm.removeItem(at: second.folder)
    try fm.createDirectory(at: second.folder, withIntermediateDirectories: true)
    try fm.createSymbolicLink(at: second.folder.appendingPathComponent("vendor.img"), withDestinationURL: s.folder.appendingPathComponent("vendor.img"))
    try second.ours(mac: pro, preboot: preboot) { _ in }
    check(try sha256(second.folder.appendingPathComponent("mac.dtb")) == sha256(parts.appendingPathComponent("j704.dtb")), "its device tree")
    func inside(_ p: String) -> Data { (try? run(URL(fileURLWithPath: a[2]).appendingPathComponent("dump.erofs").path, ["--cat", "--path=/vendor/" + p, second.folder.appendingPathComponent(System.changes).path])) ?? Data() }
    for (n, d) in radio { check(inside("firmware/" + n) == d, n) }
    let words = String(decoding: inside("build.prop"), as: UTF8.self)
    check(words.contains("ro.product.model=Apple Googlebook 14\n") && words.contains("ro.soc.model=T8142"), "its name")
    check(!inside("firmware/apple/tpmtfw-j704.bin").isEmpty && inside("firmware/apple/centauri/j704-ftab.bin").isEmpty, "its files")
    print("PASS \(checks) checks")
  }
}
