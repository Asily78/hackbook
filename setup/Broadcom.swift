// SPDX-License-Identifier: GPL-3.0-or-later
// The programs of a Broadcom radio. macOS has them as plain files, and Linux looks for them under names of its own.
// The names are those that Asahi Linux worked out (asahi_firmware/wifi.py and bluetooth.py, MIT)
import Foundation
import IOKit

struct Broadcom {
  let island: String  // Such as linosa: Apple's name for the board of the radio
  let name: String  // What Linux calls that board
  static let here = URL(fileURLWithPath: "/usr/share/firmware")

  init(_ island: String) { (self.island, name) = (island, island) }
  // The device tree of this Mac does not say it. macOS does, and Linux then asks for the name of the Mac
  init?(board: String, _ found: String? = Broadcom.here_island()) {
    guard let found else { return nil }
    (island, name) = (found, board.lowercased())
  }
  static func here_island() -> String? {
    let e = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/arm-io/wlan")
    guard e != 0 else { return nil }
    defer { IOObjectRelease(e) }
    guard let d = IORegistryEntryCreateCFProperty(e, "module-instance" as CFString, nil, 0)?.takeRetainedValue() as? Data else { return nil }
    let s = String(decoding: d.prefix { $0 != 0 }, as: UTF8.self)
    return !s.isEmpty && s.allSatisfy { $0.isASCII && $0.isLetter } ? s.lowercased() : nil
  }

  // The names start behind vendor/firmware/
  func files(from: URL = here) throws -> [String: Data] {
    let wrong = Problem("macOS has no Wi-Fi firmware for this Mac in the form that Setup knows."), fm = FileManager.default
    let blue = from.appendingPathComponent("bluetooth")
    func read(_ f: URL) throws -> Data {
      let d = try Data(contentsOf: f)
      guard !d.isEmpty, d.count < 8 << 20 else { throw wrong }
      return d
    }
    var out = [String: Data]()
    // C-4388__s-C2: the chip and its step. A Mac may have been built with more than one step, and the driver asks for its own
    let chips = try fm.contentsOfDirectory(atPath: from.appendingPathComponent("wifi").path).sorted().compactMap { n -> (URL, String, String)? in
      let p = n.dropFirst(2).components(separatedBy: "__s-"), f = from.appendingPathComponent("wifi/\(n)")
      return n.hasPrefix("C-") && p.count == 2 && fm.fileExists(atPath: f.appendingPathComponent("\(island).trx").path) ? (f, p[0], p[1].lowercased()) : nil
    }
    guard !chips.isEmpty else { throw wrong }
    for (wifi, chip, step) in chips {
      let base = "brcm/brcmfmac\(chip)\(step)-pcie.apple,\(name)"
      for (apple, linux) in [("trx", "bin"), ("clmb", "clm_blob"), ("txcb", "txcap_blob"), ("sig", "sig")] where (Int(chip) ?? 0) >= 4388 || apple != "sig" {  // Older ones have no signature
        out["\(base).\(linux)"] = try read(wifi.appendingPathComponent("\(island).\(apple)"))
      }
      // P-linosa_M-WLMT_V-a__m-4.9.txt: the module, who made it and its version. P-linosa-X0_M-... is for one kind of antenna
      for n in try fm.contentsOfDirectory(atPath: wifi.path).sorted() where n.lowercased().hasPrefix("p-\(island)") && n.hasSuffix(".txt") {
        let p = n.dropFirst("P-\(island)".count).dropLast(4).components(separatedBy: "_M-"), w = p.last!.components(separatedBy: "_V-"), v = w.count == 2 ? w[1].components(separatedBy: "__m-") : []
        guard p.count == 2, p[0].isEmpty || p[0].hasPrefix("-"), v.count == 2, [w[0], v[0], v[1]].allSatisfy({ !$0.isEmpty }) else { continue }
        out["\(base)-\(w[0])-\(v[0])-\(v[1])\(p[0]).txt"] = try Broadcom.settings(read(wifi.appendingPathComponent(n)))
      }
      guard out.keys.contains(where: { $0.hasPrefix(base + "-") && $0.hasSuffix(".txt") }) else { throw wrong }

      // BCM4388C2_24.2.241.1935_PCIE_macOS_Willamette_Linosa_CLPC_3ANT_OS_AMKOR_20260722.bin: the newest of each maker. M2 has HokkaidoES2
      let all = try fm.contentsOfDirectory(atPath: blue.path).filter { n in n.hasPrefix("BCM\(chip)\(step.uppercased())_") && ["", "es2"].contains { n.lowercased().contains("_\(island)\($0)_") } }.sorted { $0.compare($1, options: .numeric) == .orderedAscending }
      for (maker, letter) in [("AMKOR", "a"), ("MUR", "m"), ("USI", "u")] {
        for end in ["bin", "ptb"] {
          guard let n = all.last(where: { $0.hasSuffix("." + end) && $0.contains("_\(maker)_") }) else { continue }
          out["brcm/brcmbt\(chip)\(step)-apple,\(name)-\(letter).\(end)"] = try read(blue.appendingPathComponent(n))
        }
      }
    }
    return out
  }

  // Linux does not like the spaces around some of the names
  static func settings(_ d: Data) throws -> Data {
    guard let s = String(data: d, encoding: .ascii) else { throw Problem("macOS has Wi-Fi settings in an unknown form.") }
    return Data(s.split(whereSeparator: \.isNewline).compactMap { l -> String? in
      let w = l.split(separator: "=", maxSplits: 1, omittingEmptySubsequences: false)
      return w.count == 2 ? w[0].trimmingCharacters(in: .whitespaces) + "=" + w[1] + "\n" : nil
    }.joined().utf8)
  }
}
