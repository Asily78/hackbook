// SPDX-License-Identifier: GPL-3.0-or-later
// What Setup knows and decides. No windows and no changes to the disk, so the tests run this file as it is.
import CryptoKit
import Foundation
import IOKit

let GB = 1_000_000_000

struct Problem: LocalizedError {
  let errorDescription: String?
  init(_ text: String) { errorDescription = text }
}

@discardableResult func run(_ tool: String, _ arguments: [String], input: String? = nil, line: ((String) -> Void)? = nil) throws -> Data {
  let p = Process(), out = Pipe()
  p.executableURL = URL(fileURLWithPath: tool)
  p.arguments = arguments
  p.standardOutput = out
  p.standardError = line == nil ? FileHandle.nullDevice : out
  let feed = input == nil ? nil : Pipe()  // A password goes in here, never into the arguments: every program can read those
  p.standardInput = feed ?? FileHandle.nullDevice
  try p.run()
  if let feed, let input {
    _ = fcntl(feed.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1)
    try? feed.fileHandleForWriting.write(contentsOf: Data(input.utf8))
    try? feed.fileHandleForWriting.close()
  }
  var all = Data(), rest = ""
  while case let part = out.fileHandleForReading.availableData, !part.isEmpty {
    if Task.isCancelled { p.terminate() }
    guard let line else { all += part; continue }
    let pieces = (rest + String(decoding: part, as: UTF8.self)).split(whereSeparator: { $0 == "\n" || $0 == "\r" || $0 == "\r\n" })
    pieces.forEach { line(String($0)) }
    rest = String((pieces.last ?? "").suffix(200))  // A line may arrive in two parts
  }
  p.waitUntilExit()
  try Task.checkCancellation()
  #if HKTEST
  if p.terminationStatus != 0 { FileHandle.standardError.write(Data(("\(arguments) " + String(decoding: all, as: UTF8.self) + "\n").utf8)) }
  #endif
  guard p.terminationStatus == 0 else { throw Problem("\(URL(fileURLWithPath: tool).lastPathComponent) \(arguments.first { !$0.hasPrefix("-") } ?? "") stopped with error \(p.terminationStatus).") }
  return all
}

// This Mac

struct Mac {
  var model = "", board = "", chip = "", system = "", build = "", plugged = false, current = 0, minimum = 0
  var gap = 0  // Free space right behind macOS, such as the user made with Disk Utility

  var kind: Kind? { Kind.all.first { $0.board == board } }

  static func here() throws -> Mac {
    func text(_ name: String) -> String {
      var size = 0
      guard sysctlbyname(name, nil, &size, nil, 0) == 0, size > 0 else { return "" }
      var b = [CChar](repeating: 0, count: size)
      return sysctlbyname(name, &b, &size, nil, 0) == 0 ? String(cString: b) : ""
    }
    var m = Mac()
    m.model = text("hw.model")
    m.board = text("hw.target").uppercased()
    if m.board.hasSuffix("AP") { m.board.removeLast(2) }
    m.chip = text("machdep.cpu.brand_string")
    m.system = text("kern.osproductversion")
    m.build = text("kern.osversion")
    m.plugged = String(decoding: try run("/usr/bin/pmset", ["-g", "batt"]), as: UTF8.self).contains("'AC Power'")
    let disk = try plist(try run("/usr/sbin/diskutil", ["info", "-plist", "/"]))
    guard let container = disk["APFSContainerReference"] as? String else { throw Problem("Setup could not find the disk of macOS.") }
    try m.limits(plist(try run("/usr/sbin/diskutil", ["apfs", "resizeContainer", container, "limits", "-plist"])))
    return m
  }
  static func plist(_ d: Data) throws -> [String: Any] {
    guard let p = try PropertyListSerialization.propertyList(from: d, format: nil) as? [String: Any] else { throw Problem("macOS gave an unexpected answer about the disk.") }
    return p
  }
  static func gap(_ p: [String: Any]) -> Int {
    guard let now = p["ContainerCurrentSize"] as? Int, let most = p["MaximumSize"] as? Int, most - now >= GB else { return 0 }  // Less is only what partitions leave between them
    return most - now
  }
  mutating func limits(_ p: [String: Any]) throws {
    guard let now = p["ContainerCurrentSize"] as? Int ?? p["CurrentSize"] as? Int, let least = p["MinimumSizePreferred"] as? Int ?? p["MinimumSizeNoGuard"] as? Int, least > 0, least <= now
    else { throw Problem("macOS did not say how much space it can give.") }
    current = now
    minimum = least
    gap = Mac.gap(p)
  }
}

// How the disk would look. Nothing here writes to it.

struct Space {
  static let boot = 5 * GB, files = 7 * GB  // A small macOS that Apple's startup needs, and the system with room to write a new one beside it
  static let least = 16, step = 8  // GB for the user's own files
  static let spare = 15 * GB, made = 5 * GB  // Left free for macOS, and what Setup keeps there until the system is copied
  let most: Int, missing: Int  // GB for the user's files, and GB that must be freed first

  init(_ mac: Mac) {
    let ours = Space.boot + Space.files + (mac.kind?.own(mac.system) ?? true ? 0 : Apple.room / 2), room = mac.gap + max(0, mac.current - mac.minimum - Space.spare - Space.made) - ours  // The free space first. macOS keeps its reserve
    most = max(0, room / GB / Space.step * Space.step)
    missing = most >= Space.least ? 0 : (Space.least * GB - (mac.gap + mac.current - mac.minimum - Space.spare - Space.made - ours) + GB - 1) / GB
  }
  var fits: Bool { most >= Space.least }
  var suggested: Int { min(most, max(Space.least, min(128, most / 2 / Space.step * Space.step))) }
}

// What this version of Setup was made for. The file is made together with the parts
struct Pack: Codable {
  struct File: Codable { let sum: String; let size: Int }
  let boards: [String]  // Such as J813
  var tried: [String]? = nil  // Those of them that it has started on
  let builds: [String]  // Builds of macOS that it was tried with
  let version: String
  let files: [String: File]  // The folder Parts
  let google: Google
  func known(_ m: Mac?) -> Bool { m.map { (tried ?? boards).contains($0.board) } ?? false }
  func fits(_ m: Mac) -> Bool { boards.contains(m.board) && m.kind != nil && (m.system + ".").hasPrefix("27.") }
  func tried(_ m: Mac) -> Bool { builds.contains(m.build) && known(m) }

  static func read(_ folder: URL) throws -> Pack { try JSONDecoder().decode(Pack.self, from: Data(contentsOf: folder.appendingPathComponent("pack.json"))) }
  func check(_ folder: URL) throws {
    for (n, f) in files { guard try sha256(folder.appendingPathComponent(n)) == f.sum else { throw Problem("Setup is damaged. Download it again.") } }
  }
}

func hex<T: Sequence>(_ d: T) -> String where T.Element == UInt8 { d.map { String(format: "%02x", $0) }.joined() }
func sha256(_ file: URL, progress: (Int) -> Void = { _ in }) throws -> String {
  let f = try FileHandle(forReadingFrom: file)
  defer { try? f.close() }
  var h = SHA256(), n = 0
  while let b = try autoreleasepool(invoking: { try f.read(upToCount: 8 << 20) }), !b.isEmpty {
    try Task.checkCancellation()
    h.update(data: b)
    n += b.count
    progress(n)
  }
  return hex(h.finalize())
}
extension Data {
  func number(_ at: Int, _ bytes: Int = 4) -> Int { at >= 0 && at + bytes <= count ? (0..<bytes).reduce(0) { $0 | Int(self[startIndex + at + $1]) << (8 * $1) } : 0 }
  mutating func set(_ v: Int, _ at: Int, _ bytes: Int = 4) { for i in 0..<bytes { self[startIndex + at + i] = UInt8(truncatingIfNeeded: v >> (8 * i)) } }
  func text(_ at: Int, _ n: Int) -> String { at >= 0 && n >= 0 && at + n <= count ? String(decoding: self[startIndex + at..<startIndex + at + n], as: UTF8.self) : "" }
}
