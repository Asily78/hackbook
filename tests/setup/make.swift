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
    print("PASS \(checks) checks")
  }
}
