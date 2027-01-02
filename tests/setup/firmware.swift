// SPDX-License-Identifier: GPL-3.0-or-later
// The startup files of another macOS. firmware NEW_FOLDER: a small stand-in for Apple's file, from a server on this Mac.
// firmware NEW_FOLDER BOARD: the real ones for that Mac from Apple, without Recovery (about 50 MB)
import CryptoKit
import Foundation

@main struct Test {
  static var checks = 0
  static func check(_ ok: Bool, _ what: String = "", line: Int = #line) { checks += 1; if !ok { print("FAIL line \(line) \(what)"); exit(1) } }
  static func why(_ f: () throws -> Void) -> String { do { try f(); return "" } catch { return error.localizedDescription } }
  static func look(_ to: URL, _ board: String) throws {
    let p = to.appendingPathComponent("preboot/restore"), list = try Mac.plist(Data(contentsOf: p.appendingPathComponent("BuildManifest.plist"))), all = list["BuildIdentities"] as! [[String: Any]]
    check(all.count == 1 && (all[0]["Info"] as! [String: Any])["DeviceClass"] as? String == board + "ap")
    for n in ["usr/standalone/bootcaches.plist", "System/Library/CoreServices/PlatformSupport.plist", Startup.version] { check(FileManager.default.fileExists(atPath: to.appendingPathComponent("system/" + n).path), n) }
    for n in ["SystemVersion.plist", "RestoreVersion.plist", "apticket.\(board)ap.im4m", "Bootability/Bootability.trustcache"] { check(FileManager.default.fileExists(atPath: p.appendingPathComponent(n).path), n) }
  }
  static func main() {
    do { try test() } catch { print("FAIL", error.localizedDescription); exit(1) }
    print("PASS \(checks) checks")
  }
  static func test() throws {
    let a = CommandLine.arguments, fm = FileManager.default, work = URL(fileURLWithPath: a[1]), to = work.appendingPathComponent("files")
    try fm.createDirectory(at: to, withIntermediateDirectories: true)
    for k in Kind.all { for (v, own) in [("27.0", false), ("27.1", false), ("27.2", true), ("27.2.1", true), ("27.3.1", false), ("27.20", false)] { check(k.own(v) == (own || k.m5 || k.board == "J804"), k.name + " " + v) } }
    if a.count > 2 {
      let b = a[2].lowercased(), (base, name, want, have, total) = try Apple.it.small(board: b, to: to) { _ in }
      try look(to, b)
      check(name.hasSuffix(".aea") && want.count == 48 && base.size > GB && Double(have + base.size) == total)
      let image = to.appendingPathComponent("recovery/" + Source.image)  // A stand-in, so that the other sums are checked
      try put("x", image)
      var s = Source(system: to.appendingPathComponent("system"), preboot: to.appendingPathComponent("preboot"), recovery: to.appendingPathComponent("recovery")), last = 0.0
      check(why { try s.check(board: a[2], build: Apple.it.build) { last = $0 } }.contains("not complete") && last > 0.99, "everything but Recovery, \(last)")
      return print("\(s.files.count) files, \((have) >> 20) MB, without Recovery \(base.size >> 20) MB")
    }

    // The stand-in: two Macs, a link, packed and unpacked files, and a locked Recovery
    let t = work.appendingPathComponent("tree"), recovery = Data((0..<300_000).map { UInt8(truncatingIfNeeded: $0 &* 7 >> 3) })
    func put2(_ n: String, _ d: Data) throws { let u = t.appendingPathComponent(n); try fm.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true); try d.write(to: u) }
    func part(_ n: String, _ d: Data, write: Bool = true) throws -> [String: Any] { if write { try put2(n, d) }; return ["Digest": Data(SHA384.hash(data: d)), "Info": ["Path": n] as [String: Any]] }
    func noise(_ n: Int) -> Data { Data((0..<n).map { _ in UInt8.random(in: 0...255) }) }
    let clear = work.appendingPathComponent("clear"), k = SymmetricKey(size: .bits256), theirs = P256.KeyAgreement.PrivateKey()
    try recovery.write(to: clear)
    try fm.createDirectory(at: t, withIntermediateDirectories: true)
    var s = try HPKE.Sender(recipientKey: theirs.publicKey, ciphersuite: .P256_SHA256_AES_GCM_256, info: Data())
    let locked = try s.seal(k.withUnsafeBytes { Data($0) }), answer = try JSONSerialization.data(withJSONObject: ["enc-request": s.encapsulatedKey.base64EncodedString(), "wrapped-key": locked.base64EncodedString()])
    let port = 20000 + Int(getpid()) % 20000, here = "http://127.0.0.1:\(port)/"
    try run("/usr/bin/aea", ["encrypt", "-profile", "1", "-i", clear.path, "-o", t.path + "/base.dmg.aea", "-key-value", "base64:" + k.withUnsafeBytes { Data($0) }.base64EncodedString(), "-auth-data-key", "com.apple.wkms.fcs-key-url", "-auth-data-value", "base64:" + Data((here + "key").utf8).base64EncodedString(), "-auth-data-key", "com.apple.wkms.fcs-response", "-auth-data-value", "base64:" + answer.base64EncodedString()])
    try Data(theirs.pemRepresentation.utf8).write(to: work.appendingPathComponent("key"))
    var manifest: [String: Any] = ["KernelCache": try part("kernelcache.release.x", noise(600_000)), "GFX": try part("Firmware/agx/gpu.im4p", Data(repeating: 9, count: 700_000)), "BaseSystem": try part("base.dmg.aea", recovery, write: false), "OS": ["Info": ["Path": "not-here.dmg"]], "Cryptex1,AppOS": ["Info": ["Path": "nor-this.dmg"]]]
    manifest["Again"] = manifest["GFX"]
    func one(_ b: String, _ v: String, _ m: [String: Any]) -> [String: Any] { ["Info": ["DeviceClass": b, "Variant": v], "Manifest": m] }
    try put2("BuildManifest.plist", PropertyListSerialization.data(fromPropertyList: ["ProductBuildVersion": "9A9", "BuildIdentities": [one("j413ap", "Customer Erase Install (IPSW)", [:]), one("j999ap", "macOS Customer", [:]), one("j413ap", "macOS Customer", manifest)]], format: .xml, options: 0))
    for n in ["SystemVersion.plist", "RestoreVersion.plist", "PlatformSupport.plist", "usr/standalone/bootcaches.plist", "BootabilityBundle/Restore/Firmware/Bootability.dmg.trustcache", "BootabilityBundle/Restore/Bootability/B.framework/Versions/A/B", "Firmware/Manifests/restore/macOS Customer/apticket.j413ap.im4m", "zz/far"] { try put2(n, Data(n.utf8)) }
    try fm.createSymbolicLink(atPath: t.path + "/BootabilityBundle/Restore/Bootability/B.framework/B", withDestinationPath: "Versions/A/B")
    let zip = work.appendingPathComponent("mac.zip"), server = Process()
    server.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
    server.arguments = ["-I", "-c", """
      import http.server,sys,os,zipfile
      w=sys.argv[1]; t=w+'/tree'
      with zipfile.ZipFile(w+'/mac.zip','w') as z:
        for d,ds,fs in sorted(os.walk(t)):
          for f in sorted(fs+[x for x in ds if os.path.islink(d+'/'+x)]):
            p=os.path.join(d,f); i=zipfile.ZipInfo(os.path.relpath(p,t)); link=os.path.islink(p); i.external_attr=(0o120777 if link else 0o100644)<<16
            i.compress_type=0 if f.endswith('.aea') else 8
            z.writestr(i,os.readlink(p).encode() if link else open(p,'rb').read())
      b=open(w+'/mac.zip','rb').read()
      class H(http.server.BaseHTTPRequestHandler):
        def log_message(s,*a): pass
        def do_GET(s):
          if s.path=='/key': d=open(w+'/key','rb').read(); s.send_response(200)
          elif s.path=='/mac.zip':
            x,y=map(int,s.headers['Range'][6:].split('-')); d=b[x:y+1]; s.send_response(206); s.send_header('Content-Range',f'bytes {x}-{y}/{len(b)}')
          else: s.send_error(404); return
          s.send_header('Content-Length',str(len(d))); s.end_headers(); s.wfile.write(d)
      import threading
      threading.Thread(target=lambda:(sys.stdin.read(),os._exit(0)),daemon=True).start()  # It ends with the test
      http.server.ThreadingHTTPServer(('127.0.0.1',int(sys.argv[2])),H).serve_forever()
      """, work.path, "\(port)"]
    server.standardInput = Pipe()
    server.standardOutput = FileHandle.nullDevice
    server.standardError = FileHandle.nullDevice
    try server.run()
    defer { server.terminate() }
    var up = false
    for _ in 0..<50 where !up { usleep(200_000); up = (try? run("/usr/bin/curl", ["-sf", "-o", "/dev/null", here + "key"])) != nil }
    check(up, "the server")
    let b = try Data(contentsOf: zip), tail = b.suffix(22), at = tail.number(16), long = tail.number(12)
    func apple(_ sum: String? = nil, _ keys: String? = nil) -> Apple { var x = Apple(url: here + "mac.zip", build: "9A9", size: b.count, list: .init(from: at, size: long), sum: sum ?? hex(SHA256.hash(data: b[at..<at + long]))); x.keys = keys ?? here; return x }
    check(why { try apple("00").get(board: "J413", to: to) { _ in } }.contains("damaged"), "another list")
    check(why { try apple().get(board: "J414", to: to) { _ in } }.contains("damaged"), "no such Mac")
    check(why { try apple(nil, "https://wkms-public.apple.com/").get(board: "J413", to: to) { _ in } }.contains("damaged"), "a key from elsewhere")
    check(!fm.fileExists(atPath: to.path + "/done") && !fm.fileExists(atPath: to.path + "/part"))
    var last = 0.0, up2 = true
    try apple().get(board: "J413", to: to) { up2 = up2 && $0 >= last; last = $0 }
    check(up2 && last == 1, "progress")
    try look(to, "j413")
    let p = to.appendingPathComponent("preboot/restore")
    check(try Data(contentsOf: to.appendingPathComponent("recovery/" + Source.image)) == recovery, "Recovery")
    check(try fm.destinationOfSymbolicLink(atPath: p.path + "/Bootability/B.framework/B") == "Versions/A/B", "the link")
    for n in ["zz", "base.dmg.aea", "not-here.dmg"] { check(!fm.fileExists(atPath: p.path + "/" + n), n) }
    var from = Source(system: to.appendingPathComponent("system"), preboot: to.appendingPathComponent("preboot"), recovery: to.appendingPathComponent("recovery"))
    try from.check(board: "J413", build: "9A9")
    check(from.files.count == 9, "\(from.files.count)")
    check(why { try from.check(board: "J413", build: "9A8") } != "" && why { try from.check(board: "J415", build: "9A9") } != "")
    server.terminate()
    try apple().get(board: "J413", to: to) { last = $0 }  // All is there
    try fm.removeItem(at: to.appendingPathComponent("done"))
    try Data("x".utf8).write(to: p.appendingPathComponent("Firmware/agx/gpu.im4p"))
    check(why { try from.check(board: "J413", build: "9A9") } != "", "a changed file")
  }
}
