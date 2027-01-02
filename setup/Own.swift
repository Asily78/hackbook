// SPDX-License-Identifier: GPL-3.0-or-later
// The programs of the Wi-Fi chip and the trackpad, and the settings of the camera. They belong to Apple, so Setup takes them from the macOS of this Mac.
import CryptoKit
import Foundation

struct Own {
  let wireless, trackpad: Data?  // wireless is for the N1, radio for a Broadcom one: name and content
  let camera, noise: Data?
  var radio = [String: Data]()

  static func files(board: String, build: String, preboot: URL) throws -> Own {
    let from = preboot.appendingPathComponent("restore"), wrong = Problem("The firmware files of macOS are not complete. Install the newest update of macOS and try again.")
    guard let list = try? Mac.plist(Data(contentsOf: from.appendingPathComponent("BuildManifest.plist"))), list["ProductBuildVersion"] as? String == build,
      let all = list["BuildIdentities"] as? [[String: Any]], all.count == 1, let parts = all[0]["Manifest"] as? [String: [String: Any]]
    else { throw wrong }
    func path(_ p: [String: Any]?) -> String? { (p?["Info"] as? [String: Any])?["Path"] as? String }
    let radio = parts.filter { $0.key.hasPrefix("Wireless1,") }, names = Set(radio.values.compactMap(path))
    guard let kind = Kind.all.first(where: { $0.board == board.uppercased() }) else { throw wrong }
    var finger: Data?
    if kind.trackpad {
      guard let touch = path(parts["Multitouch"]), let sum = parts["Multitouch"]?["Digest"] as? Data else { throw wrong }
      let file = from.appendingPathComponent(touch)
      guard try Source.sum(file, kind: (parts["Multitouch"]?["Info"] as? [String: Any])?["Img4PayloadType"] as? String) == sum else { throw wrong }
      finger = try trackpad(Data(contentsOf: file))
    }
    var n1: Data?, broadcom: Broadcom?
    switch kind.radio {
    case .broadcom(let island): broadcom = island.map { Broadcom($0) } ?? Broadcom(board: kind.board)
    case .other: break
    case .n1:
      guard names.count == 1 else { throw wrong }
      n1 = try wireless(Data(contentsOf: from.appendingPathComponent(names.first!)), Data(contentsOf: from.appendingPathComponent("centauri/centauri.\(board.lowercased())ap.im4m")), sums: radio.values.compactMap { $0["Digest"] as? Data })
    }
    return Own(wireless: n1, trackpad: finger,
      camera: !kind.m5 ? nil : (try? Data(contentsOf: URL(fileURLWithPath: "/usr/libexec/appleh16camerad"), options: .alwaysMapped)).flatMap(camera),
      noise: noise(board), radio: try broadcom?.files() ?? [:])
  }

  // What the image processor needs for good colours and light. macOS carries it inside a program, on a page of its own. Without it the camera works, only plainer
  static func camera(_ program: Data) -> Data? {
    let head = Data([0x22, 0x24, 0x01, 0x06]), page = 4096, size = 0x6ff4
    var all = Set<Data>()  // The program is there once for each kind of processor
    for at in stride(from: program.startIndex, to: max(program.startIndex, program.endIndex - size + 1), by: page)
    where program[at..<at + 4] == head && program[at + 28] == 3 && program[at + 29] == 0xC0 {
      all.insert(Data(program[at..<at + size]))
    }
    return all.count == 1 ? all.first : nil
  }

  // The networks that clean the camera's picture on the Neural Engine. Without them the camera works with a quarter of its points
  static func noise(_ board: String) -> Data? {
    let file = URL(fileURLWithPath: "/System/Library/Isp/afpp/\(board.lowercased())/ispane.afpp")
    guard let d = try? Data(contentsOf: file, options: .alwaysMapped), d.count > 1 << 20, d.count < 64 << 20 else { return nil }
    return d
  }

  // The Wi-Fi chip takes Apple's table with the signature for this board behind it. Every part must be the one in Apple's list
  static func wireless(_ table: Data, _ ticket: Data, sums: [Data]) throws -> Data {
    let n = table.number(40)
    guard table.count > 48, table.text(32, 8) == "rkosftab", table.number(16) == 0, table.number(20) == 0, n > 0, n < 1000, 48 + n * 16 <= table.count, !ticket.isEmpty, !sums.isEmpty else { throw Problem("The Wi-Fi firmware of macOS has an unknown form.") }
    var found = Set<Data>()
    for i in 0..<n {
      let at = table.number(48 + i * 16 + 4), size = table.number(48 + i * 16 + 8)
      guard at + size <= table.count else { throw Problem("The Wi-Fi firmware of macOS is damaged.") }
      found.insert(Data(SHA384.hash(data: table[table.startIndex + at..<table.startIndex + at + size])))
    }
    guard sums.allSatisfy(found.contains) else { throw Problem("The Wi-Fi firmware of macOS is damaged.") }
    var out = table
    out.set(table.count, 16)
    out.set(ticket.count, 20)
    return out + ticket
  }

  // Apple keeps the trackpad's firmware as a property list, and the trackpad wants it in a short binary form.
  // The form is the one that Asahi Linux worked out (asahi_firmware/multitouch.py, MIT)
  static func trackpad(_ file: Data) throws -> Data {
    let wrong = Problem("The trackpad firmware of macOS has an unknown form.")
    func der(_ d: Data, _ at: inout Int) throws -> (Int, Data) {
      guard at + 2 <= d.count else { throw wrong }
      let tag = Int(d[d.startIndex + at])
      var n = Int(d[d.startIndex + at + 1])
      at += 2
      if n > 127 {
        let bytes = n & 127
        guard bytes < 5, at + bytes <= d.count else { throw wrong }
        n = (0..<bytes).reduce(0) { $0 << 8 | Int(d[d.startIndex + at + $1]) }
        at += bytes
      }
      guard at + n <= d.count else { throw wrong }
      defer { at += n }
      return (tag, Data(d[d.startIndex + at..<d.startIndex + at + n]))
    }
    var at = 0, inner = 0
    let body = try der(file, &at)
    guard body.0 == 0x30, try der(body.1, &inner).1 == Data("IM4P".utf8), try der(body.1, &inner).1 == Data("mtfw".utf8) else { throw wrong }
    _ = try der(body.1, &inner)
    let xml = try der(body.1, &inner)
    guard xml.0 == 4, let root = try XMLDocument(data: xml.1.prefix { $0 != 0 }).rootElement() else { throw wrong }
    var known = [String: XMLElement]()
    func learn(_ e: XMLElement) {
      if let id = e.attribute(forName: "ID")?.stringValue { known[id] = e }
      for c in e.children ?? [] { if let c = c as? XMLElement { learn(c) } }
    }
    learn(root)
    func real(_ e: XMLElement) throws -> XMLElement {
      guard let r = e.attribute(forName: "IDREF")?.stringValue else { return e }
      guard let k = known[r] else { throw wrong }
      return k
    }
    func pairs(_ e: XMLElement) throws -> [(String, XMLElement)] {
      let c = (try real(e).children ?? []).compactMap { $0 as? XMLElement }
      guard try real(e).name == "dict", c.count % 2 == 0 else { throw wrong }
      return try stride(from: 0, to: c.count, by: 2).map { (try real(c[$0]).stringValue ?? "", try real(c[$0 + 1])) }
    }
    func items(_ e: XMLElement) throws -> [XMLElement] { try (try real(e).children ?? []).compactMap { try ($0 as? XMLElement).map(real) } }
    let devices = try pairs(root).filter { $0.0.hasPrefix("C1FD") }
    guard devices.count == 1, devices[0].1.name == "array" else { throw wrong }
    var out = Data(), face: Int?
    func short(_ kind: UInt8, _ n: Int, _ most: Int) throws { guard n < most else { throw wrong }; out.append(kind + UInt8(n)) }
    func text(_ s: String) throws {
      let b = Data(s.utf8) + [0]
      if b.count < 0x18 { out.append(0x60 + UInt8(b.count)) } else if b.count < 256 { out += [0x78, UInt8(b.count)] } else { throw wrong }
      out += b
    }
    func add(_ e: XMLElement, interface: Bool = false) throws {
      switch e.name {
      case "true": out.append(0xF5)
      case "string": try text(e.stringValue ?? "")
      case "integer":
        let s = (e.stringValue ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
        guard let n = s.hasPrefix("0x") ? Int(s.dropFirst(2), radix: 16) : Int(s), n >= 0, n < 1 << 32 else { throw wrong }
        if n < 0x18 { out.append(UInt8(n)) } else if n < 256 { out += [0x18, UInt8(n)] } else if n < 65536 { out += [0x19, UInt8(n >> 8), UInt8(n & 255)] } else { out += [0x1A] + (0..<4).map { UInt8(n >> (24 - 8 * $0) & 255) } }
      case "data":
        guard let b = Data(base64Encoded: e.stringValue ?? "", options: .ignoreUnknownCharacters), b.count < 65536 else { throw wrong }
        while (out.count + 3) % 4 != 0 { out.append(0xD3) }  // The bytes themselves begin at a multiple of four
        out += [0x59, UInt8(b.count >> 8), UInt8(b.count & 255)] + b
      case "array":
        let all = try items(e)
        try short(0x80, all.count, 0x18)
        for x in all { try add(x, interface: interface) }
      case "dict":
        let all = try pairs(e), one = interface && !all.contains { $0.0 == "HIDRecorder Descriptor" }, there = all.contains { $0.0 == "bInterfaceNumber" }
        try short(0xA0, all.count + (one && !there ? 1 : 0), 0x10)
        func number() throws { guard face == nil else { throw wrong }; face = out.count; out.append(0) }  // The driver fills this in
        for (k, v) in all {
          try text(k)
          if one && k == "bInterfaceNumber" { try number() } else { try add(v, interface: k == "Interface Config") }
        }
        if one && !there { try text("bInterfaceNumber"); try number() }
      default: throw wrong
      }
    }
    try add(devices[0].1)
    guard let face else { throw wrong }
    var head = Data(count: 32)
    head.replaceSubrange(0..<4, with: Data("HIDF".utf8))
    for (i, v) in [1, 32, out.count, face].enumerated() { head.set(v, 4 + 4 * i) }
    return head + out
  }
}
