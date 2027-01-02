// SPDX-License-Identifier: GPL-3.0-or-later
// The startup volume takes its firmware from a macOS. The drivers know that of M5 in every macOS 27, and that of the older
// Macs only in 27.2. So an older Mac with another macOS gets the startup files of 27.2.1, from Apple's own server.
// Its macOS stays as it is. The places of the files are those that Asahi Linux worked out (asahi-installer, MIT)
import CryptoKit
import Foundation

struct Apple {
  struct File { let name: String; let packed, link: Bool; let size, full, at: Int; let crc: UInt32 }
  struct Range { let from, size: Int }
  let url, build: String, size: Int
  let list: Range, sum: String  // Apple's own list of all files at the end, which has a checksum for each
  var keys = "https://wkms-public.apple.com/"
  static let it = Apple(url: "https://updates.cdn-apple.com/2026FallFCS/c202a724-db7e-4d56-917b-110aa0226507/UniversalMac_27.2.1_26B131_Restore.ipsw", build: "26B131", size: 25_595_954_706, list: Range(from: 25_595_788_283, size: 166_325), sum: "bfe9a87f44b8d2c8a2c953c0c0d2820a4341ab8f87d327aaa6e29d11f1adab75")
  static let room = 4 * GB  // What it needs while it works
  static let wrong = Problem("The startup files from Apple are damaged or have changed. Try again, or look for a newer Hackbook Setup.")
  private static let none = ["BaseSystem", "OS", "Ap,SystemVolumeCanonicalMetadata", "RestoreRamDisk", "RestoreTrustCache"]  // Not among the files that startup needs

  static func source(_ folder: URL) throws -> Source {
    Source(system: folder.appendingPathComponent("system"), preboot: folder.appendingPathComponent("preboot"), recovery: folder.appendingPathComponent("recovery"), owners: try Source.folder("Preboot"))
  }

  // A finished folder is kept until the installation is done, so another try does not download it again
  func get(board: String, to folder: URL, progress: @escaping (Double) -> Void) throws {
    let fm = FileManager.default, done = folder.appendingPathComponent("done"), mark = Data((build + " " + board).utf8), part = folder.appendingPathComponent("part")
    if let d = try? Data(contentsOf: done), d == mark { return progress(1) }
    for n in ["system", "preboot", "recovery", "done", "part"] { try? fm.removeItem(at: folder.appendingPathComponent(n)) }
    try fm.createDirectory(at: folder, withIntermediateDirectories: true)
    defer { try? fm.removeItem(at: part) }
    let (base, name, want, have, total) = try small(board: board, to: folder, progress: progress)

    // Recovery is one large file, and Apple locks it with a key that is public
    guard !base.packed else { throw Apple.wrong }
    let disk = folder.appendingPathComponent("recovery/" + Source.image), at = try base.at + Apple.start(bytes(Range(from: base.at, size: 30), part)), locked = name.hasSuffix(".aea")
    try fm.createDirectory(at: disk.deletingLastPathComponent(), withIntermediateDirectories: true)
    try? fm.removeItem(at: part)
    try load(Range(from: at, size: base.size), locked ? part : disk) { progress(0.9 * Double(have + $0) / total) }  // The rest is for unpacking
    if locked { try run("/usr/bin/aea", ["decrypt", "-i", part.path, "-o", disk.path, "-key-value", "base64:" + key(part).base64EncodedString()]) }
    guard try Source.sum(disk) == want else { throw Apple.wrong }
    try mark.write(to: done)
    progress(1)
  }
  private func bytes(_ r: Range, _ part: URL, _ tell: @escaping (Int) -> Void = { _ in }) throws -> Data {
    try? FileManager.default.removeItem(at: part)
    try load(r, part, tell)
    return try Data(contentsOf: part)
  }

  // Everything but Recovery. Says where that one is, its checksum, and how much of all is done
  func small(board: String, to folder: URL, progress: @escaping (Double) -> Void) throws -> (File, String, Data, Int, Double) {
    let fm = FileManager.default, part = folder.appendingPathComponent("part"), d = try bytes(list, part)
    guard hex(SHA256.hash(data: d)) == sum else { throw Apple.wrong }
    let all = try Apple.files(d), names = Dictionary(all.map { ($0.name, $0) }, uniquingKeysWith: { a, _ in a })
    func need(_ n: String) throws -> File { guard let f = names[n] else { throw Apple.wrong }; return f }

    // The list of the parts for this Mac
    let about = try need("BuildManifest.plist"), raw = try Apple.unpack(about, bytes(Range(from: about.at, size: about.size + 4096), part))
    var parts = try Mac.plist(raw)
    guard parts["ProductBuildVersion"] as? String == build, let whole = parts["BuildIdentities"] as? [[String: Any]],
      let one = whole.first(where: { i in let n = i["Info"] as? [String: Any]; return (n?["DeviceClass"] as? String)?.lowercased() == board.lowercased() + "ap" && n?["Variant"] as? String == "macOS Customer" }),
      let mine = one["Manifest"] as? [String: [String: Any]]
    else { throw Apple.wrong }
    func path(_ p: [String: Any]?) -> String? { (p?["Info"] as? [String: Any])?["Path"] as? String }
    parts["BuildIdentities"] = [one]

    // Which file goes where
    let restore = folder.appendingPathComponent("preboot/restore"), system = folder.appendingPathComponent("system"), core = "System/Library/CoreServices/"
    var to = [String: [URL]]()
    func put(_ n: String, _ place: URL) throws { _ = try need(n); to[n, default: []].append(place) }
    for (k, p) in mine where !Apple.none.contains(k) && !k.hasPrefix("Cryptex") {
      guard let n = path(p), !n.split(separator: "/").contains("..") else { throw Apple.wrong }
      if to[n] == nil { try put(n, restore.appendingPathComponent(n)) }
    }
    for n in ["SystemVersion.plist", "RestoreVersion.plist", "usr/standalone/bootcaches.plist"] { try put(n, restore.appendingPathComponent(n)) }
    for n in ["SystemVersion.plist", "PlatformSupport.plist"] { try put(n, system.appendingPathComponent(core + n)) }
    try put("usr/standalone/bootcaches.plist", system.appendingPathComponent("usr/standalone/bootcaches.plist"))
    try put("BootabilityBundle/Restore/Firmware/Bootability.dmg.trustcache", restore.appendingPathComponent("Bootability/Bootability.trustcache"))
    for (from, place) in [("BootabilityBundle/Restore/Bootability/", "Bootability/"), ("Firmware/Manifests/restore/macOS Customer/", "")] {
      let some = all.filter { $0.name.hasPrefix(from) && !$0.name.hasSuffix("/") }
      guard !some.isEmpty, !some.contains(where: { $0.name.split(separator: "/").contains("..") }) else { throw Apple.wrong }
      for f in some { try put(f.name, restore.appendingPathComponent(place + f.name.dropFirst(from.count))) }
    }
    guard let image = path(mine["BaseSystem"]), let want = mine["BaseSystem"]?["Digest"] as? Data else { throw Apple.wrong }
    let base = try need(image), small = try to.keys.map(need).sorted { $0.at < $1.at }, total = Double(base.size + small.reduce(0) { $0 + $1.size })

    // Neighbours come together
    var groups = [[File]](), have = 0
    for f in small { if let l = groups.last?.last, f.at - (l.at + l.size) < 1 << 18 { groups[groups.count - 1].append(f) } else { groups.append([f]) } }
    for g in groups {
      let end = min(list.from, g.last!.at + g.last!.size + 4096), before = have, long = g.reduce(0) { $0 + $1.size }, d = try bytes(Range(from: g[0].at, size: end - g[0].at), part) { progress(0.9 * Double(before + min($0, long)) / total) }
      for f in g {
        let x = try Apple.unpack(f, d.dropFirst(f.at - g[0].at))
        for u in to[f.name]! {
          try fm.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true)
          if f.link {
            let t = String(decoding: x, as: UTF8.self)
            guard !t.hasPrefix("/"), !t.split(separator: "/").contains("..") else { throw Apple.wrong }
            try fm.createSymbolicLink(atPath: u.path, withDestinationPath: t)
          } else { try x.write(to: u) }
        }
        have += f.size
      }
    }
    try PropertyListSerialization.data(fromPropertyList: parts, format: .xml, options: 0).write(to: restore.appendingPathComponent("BuildManifest.plist"))
    return (base, image, want, have, total)
  }
  private func load(_ r: Range, _ to: URL, _ tell: @escaping (Int) -> Void) throws { try Download.get(Google(url: url, size: size, need: r.size, images: []), from: r.from, to: to, by: "Apple", progress: tell) }

  // The list at the end of a zip archive
  static func files(_ d: Data) throws -> [File] {
    var at = d.startIndex, out = [File]()
    while at + 46 <= d.endIndex, d.number(at) == 0x0201_4b50 {
      let n = d.number(at + 28, 2), more = d.number(at + 30, 2), note = d.number(at + 32, 2), end = at + 46 + n + more
      guard end + note <= d.endIndex else { throw wrong }
      var v = [d.number(at + 24), d.number(at + 20), d.number(at + 42)], x = at + 46 + n  // Full size, size, place. Large ones are in a field of their own
      while x + 4 <= end {
        let kind = d.number(x, 2), size = d.number(x + 2, 2)
        guard x + 4 + size <= end else { throw wrong }
        if kind == 1 {
          var y = x + 4
          for k in 0..<3 where v[k] == 0xffff_ffff { guard y + 8 <= x + 4 + size else { throw wrong }; v[k] = d.number(y) | d.number(y + 4) << 32; y += 8 }
        }
        x += 4 + size
      }
      let how = d.number(at + 10, 2)
      guard how == 0 || how == 8, v.allSatisfy({ $0 >= 0 && $0 < 1 << 40 }) else { throw wrong }
      out.append(File(name: String(decoding: d[at + 46..<at + 46 + n], as: UTF8.self), packed: how == 8, link: d.number(at + 38) >> 28 == 0xA, size: v[1], full: v[0], at: v[2], crc: UInt32(d.number(at + 16))))
      at = end + note
    }
    guard at == d.endIndex, !out.isEmpty else { throw wrong }
    return out
  }
  private static func start(_ d: Data) throws -> Int {  // Where a file begins behind its own small head
    guard d.count >= 30, d.number(0) == 0x0403_4b50 else { throw wrong }
    return 30 + d.number(26, 2) + d.number(28, 2)
  }
  static func unpack(_ f: File, _ d: Data) throws -> Data {
    let at = try d.startIndex + start(d)
    guard f.size < 1 << 30, f.full < 1 << 30, at + f.size <= d.endIndex else { throw wrong }
    let x = Data(d[at..<at + f.size]), out = !f.packed ? x : f.full == 0 ? Data() : (try? (x as NSData).decompressed(using: .zlib)) as Data? ?? Data()
    guard out.count == f.full, crc(out) == f.crc else { throw wrong }
    return out
  }
  private static let table = (0..<256).map { i in (0..<8).reduce(UInt32(i)) { c, _ in c >> 1 ^ (c & 1 == 1 ? 0xedb8_8320 : 0) } }
  static func crc(_ d: Data) -> UInt32 {
    table.withUnsafeBufferPointer { t in d.withUnsafeBytes { b in var c = ~UInt32(0); for x in b { c = c >> 8 ^ t[Int((c ^ UInt32(x)) & 255)] }; return ~c } }
  }

  // The head of Apple's locked file names a public key, and that opens the key of the file
  private func key(_ file: URL) throws -> Data {
    let h = try FileHandle(forReadingFrom: file)
    defer { try? h.close() }
    guard let d = try h.read(upToCount: 1 << 16), d.count > 12, d.prefix(4) == Data("AEA1".utf8) else { throw Apple.wrong }
    var at = 12, about = [String: Data]()
    let end = 12 + d.number(8)
    guard end <= d.count else { throw Apple.wrong }
    while at + 4 <= end {
      let n = d.number(at)
      guard n > 4, at + n <= end, let zero = d[at + 4..<at + n].firstIndex(of: 0) else { throw Apple.wrong }
      about[String(decoding: d[at + 4..<zero], as: UTF8.self)] = Data(d[(zero + 1)..<at + n])
      at += n
    }
    struct Answer: Codable { let request, key: String; enum CodingKeys: String, CodingKey { case request = "enc-request", key = "wrapped-key" } }
    guard let place = about["com.apple.wkms.fcs-key-url"].map({ String(decoding: $0, as: UTF8.self) }), place.hasPrefix(keys), let u = URL(string: place),
      let a = about["com.apple.wkms.fcs-response"].flatMap({ try? JSONDecoder().decode(Answer.self, from: $0) }), let sent = Data(base64Encoded: a.request), let locked = Data(base64Encoded: a.key)
    else { throw Apple.wrong }
    return try Apple.open(pem: Apple.ask(u), sent: sent, locked: locked)
  }
  static func open(pem: Data, sent: Data, locked: Data) throws -> Data {
    do {
      var r = try HPKE.Recipient(privateKey: P256.KeyAgreement.PrivateKey(pemRepresentation: String(decoding: pem, as: UTF8.self)), ciphersuite: .P256_SHA256_AES_GCM_256, info: Data(), encapsulatedKey: sent)
      let k = try r.open(locked)
      guard k.count == 32 else { throw wrong }
      return k
    } catch { throw wrong }
  }
  private static func ask(_ u: URL) throws -> Data {
    for n in 0..<5 {
      try Task.checkCancellation()
      let done = DispatchSemaphore(value: 0)
      nonisolated(unsafe) var out: Data?
      var r = URLRequest(url: u, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
      r.httpShouldHandleCookies = false
      URLSession.shared.dataTask(with: r) { d, a, _ in if (a as? HTTPURLResponse)?.statusCode == 200 { out = d }; done.signal() }.resume()
      done.wait()
      if let out { return out }
      if n < 4 { sleep(UInt32(n + 1)) }
    }
    throw Problem("Apple's server did not answer. Check the internet connection and try again.")
  }
}
