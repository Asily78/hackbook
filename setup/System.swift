// SPDX-License-Identifier: GPL-3.0-or-later
// Makes the system on this Mac: Google's image from Google's own server, our parts, and the few files that belong to this Mac.
// None of Google's files is in this app. Everything here runs as the user and only writes into one folder.
import Compression
import CryptoKit
import Foundation

struct Google: Codable, Equatable {  // The recovery image that Google offers for the HP Googlebook 14
  struct Image: Codable, Equatable { let name: String; let offset, size: Int; let sum: String }  // Where it is in the unpacked file
  let url: String
  let size, need: Int  // Of the download, and how much of it holds the images
  let images: [Image]
}

final class Download: NSObject, URLSessionDataDelegate {
  private let file: FileHandle, want, from: Int, by: String, progress: (Int) -> Void
  private var have: Int, problem: Error?
  private let done = DispatchSemaphore(value: 0)

  // Goes on where it stopped before, also after the network was away
  static func get(_ g: Google, from: Int = 0, to: URL, by: String = "Google", progress: @escaping (Int) -> Void) throws {
    let fm = FileManager.default
    if !fm.fileExists(atPath: to.path) { fm.createFile(atPath: to.path, contents: nil) }
    var tries = 0
    while true {
      let before = try fm.attributesOfItem(atPath: to.path)[.size] as? Int ?? 0
      if before >= g.need { return }
      do {
        try Download(to, before, g.need, from, by, progress).run(g)
        return
      } catch {
        try Task.checkCancellation()
        let now = try fm.attributesOfItem(atPath: to.path)[.size] as? Int ?? 0
        tries = now > before ? 0 : tries + 1
        if error is Problem || tries > 5 { throw error is Problem ? error : Problem("The download stopped. Check the internet connection and try again. It goes on where it was.") }
        for _ in 0..<(10 * tries) { try Task.checkCancellation(); usleep(200_000) }
      }
    }
  }
  private init(_ f: URL, _ have: Int, _ want: Int, _ from: Int, _ by: String, _ progress: @escaping (Int) -> Void) throws {
    (file, self.have, self.want, self.from, self.by, self.progress) = (try FileHandle(forWritingTo: f), have, want, from, by, progress)
    try file.seekToEnd()
  }
  private func run(_ g: Google) throws {
    defer { try? file.close() }
    let settings = URLSessionConfiguration.ephemeral
    settings.timeoutIntervalForRequest = 30
    settings.timeoutIntervalForResource = 7 * 86400
    let s = URLSession(configuration: settings, delegate: self, delegateQueue: nil)
    defer { s.invalidateAndCancel() }
    var r = URLRequest(url: URL(string: g.url)!)
    r.setValue("bytes=\(from + have)-\(from + want - 1)", forHTTPHeaderField: "Range")
    r.setValue("identity", forHTTPHeaderField: "Accept-Encoding")  // Otherwise the server packs it once more, and the parts do not fit together
    size = g.size
    let t = s.dataTask(with: r)
    t.resume()
    while done.wait(timeout: .now() + 0.3) == .timedOut { if Task.isCancelled { t.cancel() } }
    if let problem { throw problem }
    guard have >= want else { throw URLError(.networkConnectionLost) }
  }
  private var size = 0
  func urlSession(_ s: URLSession, dataTask t: URLSessionDataTask, didReceive r: URLResponse, completionHandler answer: @escaping (URLSession.ResponseDisposition) -> Void) {
    let h = r as? HTTPURLResponse
    if h?.statusCode == 206, h?.value(forHTTPHeaderField: "Content-Range") == "bytes \(from + have)-\(from + want - 1)/\(size)" { return answer(.allow) }
    problem = (h?.statusCode ?? 500) >= 500 ? URLError(.badServerResponse) : Problem("\(by) changed or removed this version of the system. Look for a newer Hackbook Setup.")
    answer(.cancel)
  }
  func urlSession(_ s: URLSession, dataTask t: URLSessionDataTask, didReceive d: Data) {
    do { try file.write(contentsOf: d); have += d.count; progress(have) } catch { problem = Problem("There is not enough space for the download."); t.cancel() }
  }
  func urlSession(_ s: URLSession, task: URLSessionTask, didCompleteWithError e: Error?) { if problem == nil { problem = e }; done.signal() }
}

struct System {
  static let home = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Hackbook Setup")
  let folder: URL  // Where the finished files go
  let parts, tools: URL  // Our files and programs in this app
  let pack: Pack
  var zip: URL { folder.appendingPathComponent("google.zip") }
  var kept: URL { folder.appendingPathComponent("vendor") }  // The few files of Google that changes.img is made with. An update needs no download then
  static let changes = "changes.img", first = "first.img"
  static let room = 13 * GB  // What it needs while it works
  static let apple = "apple"  // The startup files of another macOS, see Apple.swift

  // Everything for a new installation. Steps: 0 download, 1 unpack, 2 make
  func make(mac: Mac, preboot: URL, progress: @escaping (Int, Double) -> Void) throws {
    let fm = FileManager.default
    try fm.createDirectory(at: folder, withIntermediateDirectories: true)
    try pack.check(parts)
    if try !images() {
      try Download.get(pack.google, to: zip) { progress(0, Double($0) / Double(pack.google.need)) }
      do { try unpack { progress(1, $0) } } catch let e as Damaged { try? fm.removeItem(at: zip); throw e }
    }
    try? fm.removeItem(at: zip)
    try ours(mac: mac, preboot: preboot) { progress(2, $0) }
  }
  struct Damaged: LocalizedError { var errorDescription: String? { "The download was damaged. Try again." } }

  func images() throws -> Bool {
    try pack.google.images.allSatisfy { i in
      let f = folder.appendingPathComponent(i.name)
      return try FileManager.default.fileExists(atPath: f.path) && sha256(f) == i.sum
    }
  }
  // The four images of Android out of the one file in the archive. They have a fixed place in it, and a checksum
  func unpack(progress: (Double) -> Void) throws {
    let all = pack.google.images, end = all.map { $0.offset + $0.size }.max()!, fm = FileManager.default
    let f = try FileHandle(forReadingFrom: zip)
    defer { try? f.close() }
    guard let head = try f.read(upToCount: 30), head.count == 30, head.number(0) == 0x0403_4b50, head.number(8, 2) == 8 else { throw Damaged() }
    try f.seek(toOffset: UInt64(30 + head.number(26, 2) + head.number(28, 2)))
    let files = try all.map { i -> FileHandle in
      let to = folder.appendingPathComponent(i.name)
      fm.createFile(atPath: to.path, contents: nil)
      return try FileHandle(forWritingTo: to)
    }
    defer { files.forEach { try? $0.close() } }
    var sums = all.map { _ in SHA256() }, at = 0, s = compression_stream(dst_ptr: UnsafeMutablePointer(bitPattern: 1)!, dst_size: 0, src_ptr: UnsafePointer(bitPattern: 1)!, src_size: 0, state: nil)
    guard compression_stream_init(&s, COMPRESSION_STREAM_DECODE, COMPRESSION_ZLIB) == COMPRESSION_STATUS_OK else { throw Damaged() }
    defer { compression_stream_destroy(&s) }
    let size = 4 << 20, out = UnsafeMutablePointer<UInt8>.allocate(capacity: size)
    defer { out.deallocate() }
    while at < end {
      try Task.checkCancellation()
      guard let d = try autoreleasepool(invoking: { try f.read(upToCount: size) }), !d.isEmpty else { throw Damaged() }
      try d.withUnsafeBytes { b in
        s.src_ptr = b.bindMemory(to: UInt8.self).baseAddress!
        s.src_size = d.count
        while at < end {
          (s.dst_ptr, s.dst_size) = (out, size)
          let r = compression_stream_process(&s, 0), n = size - s.dst_size
          for (k, i) in all.enumerated() {
            let a = max(at, i.offset), z = min(at + n, i.offset + i.size)
            if a < z {
              let piece = Data(bytesNoCopy: out + (a - at), count: z - a, deallocator: .none)
              sums[k].update(data: piece)
              do { try files[k].write(contentsOf: piece) } catch { throw Problem("There is not enough space to unpack the system.") }
            }
          }
          at += n
          if r == COMPRESSION_STATUS_ERROR { throw Damaged() }
          if r == COMPRESSION_STATUS_END, at < end { throw Damaged() }
          if n < size { break }
        }
      }
      progress(min(1, Double(at) / Double(end)))
    }
    for (k, i) in all.enumerated() { guard hex(sums[k].finalize()) == i.sum else { throw Damaged() } }
  }

  // How the files of make.json are made
  private struct Make: Codable {
    struct Item: Codable { let how, label: String; let mode: Int }
    let files: [String: Item]
    let without, settings: [String]
  }
  static let radio = "lib64/libwifi-hal.so"

  // Our own part: the layer over Google's files and the first files. Also all that an update needs
  func ours(mac: Mac, preboot: URL, progress: (Double) -> Void) throws {
    let fm = FileManager.default, m = try JSONDecoder().decode(Make.self, from: Data(contentsOf: parts.appendingPathComponent("make.json")))
    let own = try Own.files(board: mac.board, build: mac.build, preboot: preboot), voice = folder.appendingPathComponent("speaker.sgv")
    guard let kind = mac.kind else { throw Problem("Hackbook does not work on this Mac yet.") }
    try? fm.removeItem(at: voice)
    progress(0.1)
    try? Speakers.make(tool: tools.appendingPathComponent("aurora-speaker-tuning"), work: folder, out: voice)  // Without it only the speakers stay silent
    progress(0.3)
    var add = Data()
    for (path, i) in m.files.sorted(by: { $0.key < $1.key }) {
      let w = i.how.split(separator: " ").map(String.init), data: Data
      switch w[0] {
      case "wireless": guard let d = own.wireless else { continue }; data = d
      case "trackpad": guard let d = own.trackpad else { continue }; data = d
      case "camera": guard let d = own.camera else { continue }; data = d
      case "noise": guard let d = own.noise else { continue }; data = d
      case "neural": guard let d = try? Data(contentsOf: folder.deletingLastPathComponent().appendingPathComponent("neural.bin")) else { continue }; data = d  // Networks for the test, see tests/neural
      case "speakers": guard let d = try? Data(contentsOf: voice), !d.isEmpty else { continue }; data = d
      case "mac": data = Data("\(mac.board) \(mac.system)\n".utf8)
      case "copy": data = try google(w[1])
      case "wifi": data = try System.wifi(google(w[1]))
      case "settings": data = System.settings(try google(w[1]), m.without, m.settings.map { $0.replacingOccurrences(of: "Googlebook 13", with: kind.size > 0 ? "Googlebook \(kind.size)" : "Googlebook").replacingOccurrences(of: "T8142", with: kind.soc) })
      default: throw Problem("Setup is damaged. Download it again.")
      }
      // The names in the list are those for the 13-inch Mac
      let path = ["wireless", "trackpad", "noise"].contains(w[0]) ? path.replacingOccurrences(of: "j813", with: mac.board.lowercased()) : path
      add += System.entry("vendor/" + path, data, mode: i.mode, label: i.label)
    }
    for (n, d) in own.radio.sorted(by: { $0.key < $1.key }) { add += System.entry("vendor/firmware/" + n, d, mode: 0o644, label: "u:object_r:vendor_firmware_file:s0") }
    try? fm.removeItem(at: voice)
    let tar = folder.appendingPathComponent("changes.tar"), out = folder.appendingPathComponent(System.changes)
    defer { try? fm.removeItem(at: tar) }
    for f in [tar, out] { try? fm.removeItem(at: f) }
    var all = try Data(contentsOf: parts.appendingPathComponent("own.tar"))
    while all.count >= 512, all.suffix(512).allSatisfy({ $0 == 0 }) { all.removeLast(512) }  // Its end moves behind our files
    try (all + add + Data(count: 1024)).write(to: tar)
    progress(0.5)
    try run(tools.appendingPathComponent("mkfs.erofs").path, ["--quiet", "--tar=f", "-b4096", "-T1230768000", "-Uclear", "-zlz4", out.path, tar.path])
    try run(tools.appendingPathComponent("fsck.erofs").path, [out.path])
    progress(0.9)
    try (Data(contentsOf: parts.appendingPathComponent(System.first)) + System.cpio(own.trackpad.map { [("lib/firmware/apple/tpmtfw-\(mac.board.lowercased()).bin", $0)] } ?? [])).write(to: folder.appendingPathComponent(System.first))
    for n in ["Image", "mac.dtb"] {
      try? fm.removeItem(at: folder.appendingPathComponent(n))
      try fm.copyItem(at: parts.appendingPathComponent(n == "mac.dtb" ? kind.tree : n), to: folder.appendingPathComponent(n))
    }
    progress(1)
  }
  private func google(_ path: String) throws -> Data {
    let f = kept.appendingPathComponent(pack.google.images[0].sum.prefix(12) + "/" + path)
    if let d = try? Data(contentsOf: f), !d.isEmpty { return d }
    let d = try run(tools.appendingPathComponent("dump.erofs").path, ["--cat", "--path=/" + path, folder.appendingPathComponent("vendor.img").path])
    guard !d.isEmpty else { throw Problem("The system from Google has another form than expected.") }
    try FileManager.default.createDirectory(at: f.deletingLastPathComponent(), withIntermediateDirectories: true)
    try d.write(to: f)
    return d
  }
  // An update can be made without Google's images when all that it needs of them is still here
  var light: Bool {
    guard let m = try? JSONDecoder().decode(Make.self, from: Data(contentsOf: parts.appendingPathComponent("make.json"))) else { return false }
    return m.files.values.map { $0.how.split(separator: " ") }.filter { ["copy", "wifi", "settings"].contains($0[0]) }
      .allSatisfy { FileManager.default.fileExists(atPath: kept.appendingPathComponent(pack.google.images[0].sum.prefix(12) + "/" + $0[1]).path) }
  }
  func clean() { for n in pack.google.images.map(\.name) + [System.changes, System.first, "Image", "mac.dtb", "google.zip", System.apple] { try? FileManager.default.removeItem(at: folder.appendingPathComponent(n)) } }

  // Google's Wi-Fi library passes on an empty answer of any radio that is not from Qualcomm. It has to say "not supported"
  // instead, and Android uses its own list then: wifi_get_supported_iface_concurrency_matrix is a jump, and its target returns -3
  static func wifi(_ d: Data) throws -> Data {
    let at = 0x91178, w = d.number(at), jump = (w & 0x3ff_ffff) - ((w & 0x200_0000) << 1), to = at + jump * 4
    guard w >> 26 == 5, to > 0, to + 8 <= d.count else { throw Problem("The Wi-Fi library of Google has another form than expected.") }
    var out = d
    out.set(0x1280_0040, to)
    out.set(0xd65f_03c0, to + 4)
    return out
  }
  static func settings(_ d: Data, _ without: [String], _ new: [String]) -> Data {
    let kept = String(decoding: d, as: UTF8.self).split(separator: "\n", omittingEmptySubsequences: false).filter { l in
      !without.contains { l.hasPrefix($0 + "=") || l.hasPrefix($0 + "?=") }
    }
    return Data((kept.joined(separator: "\n").trimmingCharacters(in: .newlines) + "\n" + new.joined(separator: "\n") + "\n").utf8)
  }

  // One file for a tar archive, with its SELinux name in front
  static func entry(_ name: String, _ d: Data, mode: Int, label: String) -> Data {
    func head(_ name: String, _ size: Int, _ mode: Int, _ kind: Character) -> Data {
      var h = Data(count: 512)
      func put(_ s: String, _ at: Int) { h.replaceSubrange(at..<at + s.utf8.count, with: Data(s.utf8)) }
      func oct(_ v: Int, _ n: Int) -> String { let s = String(v, radix: 8); return String(repeating: "0", count: n - s.count) + s }
      put(name, 0); put(oct(mode, 7), 100); put(oct(0, 7), 108); put(oct(0, 7), 116); put(oct(size, 11), 124); put(oct(1_230_768_000, 11), 136)
      put("        ", 148); put(String(kind), 156); put("ustar", 257); put("00", 263)
      put(oct(h.reduce(0) { $0 + Int($1) }, 6) + "\0 ", 148)
      return h
    }
    func full(_ d: Data) -> Data { d + Data(count: (512 - d.count % 512) % 512) }
    let text = " SCHILY.xattr.security.selinux=\(label)\n"
    var n = text.utf8.count + 1
    while "\(n)".utf8.count + text.utf8.count != n { n += 1 }  // The length counts itself
    let more = Data("\(n)\(text)".utf8)
    return head("././@PaxHeader", more.count, 0, "x") + full(more) + head(name, d.count, mode, "0") + full(d)
  }
  static func cpio(_ files: [(String, Data)]) -> Data {
    var out = Data()
    func four() { out.append(Data(count: (4 - out.count % 4) % 4)) }
    for (i, (name, d)) in (files + [("TRAILER!!!", Data())]).enumerated() {
      let mode = i < files.count ? 0o100644 : 0
      out += Data(("070701" + [900_000 + i, mode, 0, 0, 1, 0, d.count, 0, 0, 0, 0, name.utf8.count + 1, 0].map { String(format: "%08X", $0) }.joined() + name + "\0").utf8)
      four(); out += d; four()
    }
    return out
  }
}
