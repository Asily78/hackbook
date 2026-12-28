// SPDX-License-Identifier: GPL-3.0-or-later
// Reads what macOS knows about the speakers of this Mac, and turns it into the file that the driver plays them with.
// Everything comes from the macOS that is running and belongs to this Mac only. Without it the speakers stay silent.
//
// Follows the speaker collection of the Aurora Silicon installer, which is based on aurora-audio-dsp by saku (both MIT, see licenses).
import AudioToolbox
import CryptoKit
import Foundation

enum Speakers {
  static let tunings = URL(fileURLWithPath: "/System/Library/Audio/Tunings")
  static let component = URL(fileURLWithPath: "/System/Library/Components/AudioDSP.component/Contents/MacOS/AudioDSP")
  static let unknown = Problem("macOS describes the speakers of this Mac in an unknown way.")

  // The finished file. "tool" is the compiler in this app, "work" a private folder
  static func make(tool: URL, work: URL, out: URL, program: String = Bundle.main.executablePath!) throws {
    let fm = FileManager.default, folder = work.appendingPathComponent("speakers"), id = work.appendingPathComponent("speakers.id")
    defer { try? fm.removeItem(at: folder); try? fm.removeItem(at: id) }
    try? fm.removeItem(at: folder)
    let (files, board, unit) = try collect(work: work, program: program)
    for (n, d) in files {
      guard admitted(n) else { throw unknown }
      let to = folder.appendingPathComponent(n)
      try fm.createDirectory(at: to.deletingLastPathComponent(), withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
      guard fm.createFile(atPath: to.path, contents: d, attributes: [.posixPermissions: 0o600]) else { throw unknown }
    }
    try Data(unit.utf8).write(to: id)
    try run(tool.path, ["compile", "--board", board, "--unit-id-file", id.path, "--voicing-pre", "--bundle", folder.path, "-o", out.path])
  }

  static func collect(work: URL, program: String) throws -> (files: [String: Data], board: String, unit: String) {
    func ioreg(_ a: [String]) throws -> [[String: Any]] {
      let d = try run("/usr/sbin/ioreg", ["-a", "-r"] + a)
      return d.isEmpty ? [] : try PropertyListSerialization.propertyList(from: d, format: nil) as? [[String: Any]] ?? []
    }
    let nodes = try ioreg(["-p", "IODeviceTree", "-n", "audio", "-k", "acoustic-id"]).filter { $0["acoustic-id"] is Data }
    guard nodes.count == 1, let raw = nodes[0]["acoustic-id"] as? Data, raw.count == 4, case let n = raw.number(0), n > 0, n < 100000 else { throw unknown }
    let aid = "AID\(n)", root = try ioreg(["-d", "1", "-p", "IODeviceTree", "-n", "device-tree"])
    guard root.count == 1, var board = (root[0]["target-type"] as? Data).map({ String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }), let serial = (root[0]["serial-number"] as? Data)?.prefix(while: { $0 != 0 }),
      1...64 ~= serial.count, serial.allSatisfy({ 0x21...0x7e ~= $0 })
    else { throw unknown }
    if board.hasSuffix("AP") { board.removeLast(2) }
    board = board.lowercased()
    let unit = hex(SHA256.hash(data: Data("aurora-speaker-unit-v1\0".utf8) + serial))  // The serial number itself is not kept
    let speaker = try ioreg(["-c", "AppleEmbeddedAudioDevice", "-k", "speakerID"]).filter { $0["device UID"] as? String == "Speaker" }
    var system = [CChar](repeating: 0, count: 64), size = 64
    sysctlbyname("kern.osversion", &system, &size, nil, 0)
    let build = String(cString: system)

    var own = try folder(tunings.appendingPathComponent(aid)), shared = [String: Data]()
    let config = "Config/\(aid).plist", database = "DeviceDSPDatabase.plist", source = aid + "/DSP/DSPDatabase.plist"
    own = Dictionary(uniqueKeysWithValues: own.map { (aid + "/" + $0.key, $0.value) })
    guard let entry = own[source], let all = try plist(entry) as? [String: Any], Array(all.keys) == [aid], let modes = all[aid] as? [String: Any] else { throw unknown }
    for p in paths(modes["Built-in Speaker"]) {
      guard admitted(p), p.hasPrefix(aid + "/") ? own[p] != nil : p.hasPrefix("Common/") else { throw unknown }
      if p.hasPrefix("Common/") { shared[p] = try file(tunings, p) }
    }
    var files = own.merging(shared) { a, _ in a }
    files[database] = entry
    files[config] = try file(tunings, config)
    var loud: Data?
    let manager = "DRC/loudness-manager.plist"
    if let d = try? file(tunings, manager), ((try plist(d) as? [String: Any])?["Supported_Hardware"] as? [String])?.contains(aid) == true { loud = d; files[manager] = d }
    let thiele = nodes[0]["speaker-thiele-small"] as? Data
    if let thiele { guard 1...4096 ~= thiele.count else { throw unknown }; files["speaker-thiele-small.bin"] = thiele }

    let program_ = try Data(contentsOf: component)
    let lattice = try one(program_, find: Table.lattice)
    files["lsm2-mask-lattice.bin"] = lattice
    let detector = try? one(program_, find: Table.quadrature)
    if let detector { files["buzzkill-quadrature.bin"] = detector }

    func record(_ p: String, _ d: Data, _ more: [String: Any] = [:]) -> [String: Any] { ["path": p, "bytes": d.count, "sha256": hex(SHA256.hash(data: d))].merging(more) { a, _ in a } }
    var list: [String: Any] = [
      "board": board, "unit_id": unit, "speaker_id": (speaker.count == 1 ? speaker[0]["speakerID"] as? Int : nil) as Any? ?? NSNull(), "schema": 2, "kind": "aurora-audio-tuning",
      "source_file_count": own.count, "complete": true, "acoustic_id": n, "aid": aid, "macos_build": build,
      "speaker_thiele_small": thiele.map { record("speaker-thiele-small.bin", $0) } as Any? ?? NSNull(),
      "device_dsp_database": database, "device_dsp_database_source": source, "config": config,
      "shared_files": shared.keys.sorted().map { record($0, shared[$0]!) }, "loudness_manager": loud.map { record(manager, $0) } as Any? ?? NSNull(),
      "lsm2_mask_lattice": record("lsm2-mask-lattice.bin", lattice, ["version": 1, "format": "u64le-exclusive-ends", "entries": 100]),
      "files": own.keys.sorted().map { record($0, own[$0]!) } + [config, database].map { record($0, files[$0]!) }, "based_on": "aurora-audio-dsp by saku (MIT)",
    ]
    if let detector { list["buzzkill_quadrature"] = record("buzzkill-quadrature.bin", detector, ["version": 1, "format": "f32le-sos4-output-major", "sections": 4]) }
    // Without the missing values the parts of the graph that need them stay quiet, so a failure here does not stop anything
    if let fill = try? Values.collect(own.merging(shared) { a, _ in a }, aid: aid, build: build, unit: unit, work: work, program: program) {
      files["lsm2-param-fill.bin"] = fill.data
      list["lsm2_param_fill"] = record("lsm2-param-fill.bin", fill.data, ["version": 2, "format": Values.format, "aid": aid, "macos_build": build, "unit_id": unit, "unit_versions": fill.versions])
    }
    files["manifest.json"] = try JSONSerialization.data(withJSONObject: list, options: [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes])
    return (files, board, unit)
  }

  static func plist(_ d: Data) throws -> Any { try PropertyListSerialization.propertyList(from: d, format: nil) }
  private static func paths(_ x: Any?) -> [String] {
    if let d = x as? [String: Any] { return d.flatMap { k, v in k == "Path" ? (v as? String).map { [$0] } ?? paths(v) : paths(v) } }
    return (x as? [Any])?.flatMap(paths) ?? []
  }
  private static func admitted(_ p: String) -> Bool {
    !p.contains("\\") && !p.contains("\0") && p.split(separator: "/", omittingEmptySubsequences: false).allSatisfy { !["", ".", "..", ".DS_Store"].contains($0) && !$0.hasPrefix("._") }
  }
  private static func file(_ root: URL, _ name: String) throws -> Data {
    let f = root.appendingPathComponent(name)
    guard f.resolvingSymlinksInPath().path == f.path, let d = try? Data(contentsOf: f), d.count < 64 << 20 else { throw unknown }
    return d
  }
  // All files of a folder. A link becomes a copy of its file, and one that leaves the folder is refused
  private static func folder(_ root: URL) throws -> [String: Data] {
    let fm = FileManager.default
    var out = [String: Data](), size = 0
    for n in try fm.subpathsOfDirectory(atPath: root.path) where admitted(n) {
      let f = root.appendingPathComponent(n), real = f.resolvingSymlinksInPath()
      var isFolder: ObjCBool = false
      guard real.path.hasPrefix(root.path + "/"), fm.fileExists(atPath: real.path, isDirectory: &isFolder) else { throw unknown }
      if isFolder.boolValue { guard real.path == f.path else { throw unknown }; continue }
      let d = try Data(contentsOf: real)
      size += d.count
      guard out.count < 1024, size < 64 << 20 else { throw unknown }
      out[n] = d
    }
    guard !out.isEmpty else { throw unknown }
    return out
  }

  // Two tables inside Apple's sound component. They are found by what they look like, never by a place or a checksum,
  // and there has to be exactly one in every part of the file, the same in all of them
  private static func one(_ file: Data, find: (UnsafeRawBufferPointer) throws -> [Data]) throws -> Data {
    try file.withUnsafeBytes { all in
      let b = { (at: Int, n: Int) throws -> UnsafeRawBufferPointer in
        guard at >= 0, n >= 0, at <= all.count, n <= all.count - at else { throw unknown }
        return UnsafeRawBufferPointer(rebasing: all[at..<at + n])
      }
      let magic = try b(0, 8).loadUnaligned(as: UInt32.self).bigEndian, wide = magic == 0xcafe_babf
      var parts = [UnsafeRawBufferPointer]()
      if wide || magic == 0xcafe_babe {
        let n = Int(all.loadUnaligned(fromByteOffset: 4, as: UInt32.self).bigEndian), step = wide ? 32 : 20
        guard 1...64 ~= n else { throw unknown }
        let table = try b(8, n * step)
        for i in 0..<n {
          let at = i * step + 8
          parts.append(try wide ? b(Int(table.loadUnaligned(fromByteOffset: at, as: UInt64.self).bigEndian), Int(table.loadUnaligned(fromByteOffset: at + 8, as: UInt64.self).bigEndian))
            : b(Int(table.loadUnaligned(fromByteOffset: at, as: UInt32.self).bigEndian), Int(table.loadUnaligned(fromByteOffset: at + 4, as: UInt32.self).bigEndian)))
        }
      } else { parts = [all] }
      let found = try parts.map { p -> Data in
        let f = try find(p)
        guard f.count == 1 else { throw unknown }
        return f[0]
      }
      guard Set(found).count == 1 else { throw unknown }
      return found[0]
    }
  }
}

private enum Table {
  // The constant data of a program: where it is in the file, and its address
  static func constants(_ p: UnsafeRawBufferPointer, _ segments: Set<String>) throws -> [(data: UnsafeRawBufferPointer, address: UInt64)] {
    func word(_ at: Int) throws -> Int { guard at + 4 <= p.count else { throw Speakers.unknown }; return Int(p.loadUnaligned(fromByteOffset: at, as: UInt32.self)) }
    func name(_ at: Int) -> String { String(decoding: p[at..<at + 16].prefix { $0 != 0 }, as: UTF8.self) }
    guard p.count > 32, try word(0) == 0xfeed_facf else { throw Speakers.unknown }
    var at = 32, out = [(data: UnsafeRawBufferPointer, address: UInt64)]()
    let end = 32 + (try word(20))
    guard end <= p.count else { throw Speakers.unknown }
    for _ in 0..<(try word(16)) {
      let size = try word(at + 4)
      guard size >= 8, at + size <= end else { throw Speakers.unknown }
      if try word(at) == 0x19 {
        guard size >= 72, case let n = try word(at + 64), 72 + n * 80 <= size else { throw Speakers.unknown }
        for s in stride(from: at + 72, to: at + 72 + n * 80, by: 80) where name(s) == "__const" && segments.contains(name(s + 16)) {
          if [1, 12, 18].contains(try word(s + 64) & 255) { continue }  // Nothing in the file
          let long = Int(p.loadUnaligned(fromByteOffset: s + 40, as: UInt64.self)), from = try word(s + 48)
          guard long >= 0, from <= p.count, long <= p.count - from else { throw Speakers.unknown }
          out.append((UnsafeRawBufferPointer(rebasing: p[from..<from + long]), p.loadUnaligned(fromByteOffset: s + 32, as: UInt64.self)))
        }
      }
      at += size
    }
    return out
  }

  // 100 ends of groups of frequencies: 1 to 64, then growing up to 321
  static func lattice(_ p: UnsafeRawBufferPointer) throws -> [Data] {
    let all = try constants(p, ["__TEXT"])
    guard all.count == 1 else { throw Speakers.unknown }
    let d = all[0].data, first = Int((8 - all[0].address % 8) % 8)
    return stride(from: first, through: d.count - 800, by: 8).compactMap { at in
      func v(_ i: Int) -> UInt64 { d.loadUnaligned(fromByteOffset: at + i * 8, as: UInt64.self) }
      guard v(0) == 1, (0..<64).allSatisfy({ v($0) == $0 + 1 }), (1..<100).allSatisfy({ v($0) > v($0 - 1) }), v(99) == 321 else { return nil }
      return Data(d[at..<at + 800])
    }
  }

  // Four filters of the form b0 b1 b2 a1 a2, and four more behind them that let everything pass
  static func quadrature(_ p: UnsafeRawBufferPointer) throws -> [Data] {
    try constants(p, ["__TEXT", "__DATA_CONST", "__DATA"]).flatMap { d, address in
      stride(from: Int((4 - address % 4) % 4), through: d.count - 160, by: 4).compactMap { at -> Data? in
        func v(_ i: Int) -> Float { d.loadUnaligned(fromByteOffset: at + i * 4, as: Float.self) }
        guard v(2) == 1 else { return nil }
        for s in 0..<8 {
          let b0 = v(s * 5), b1 = v(s * 5 + 1), b2 = v(s * 5 + 2), a1 = Double(v(s * 5 + 3)), a2 = Double(v(s * 5 + 4))
          guard b0.isFinite, b1.isFinite, b2.isFinite, a1.isFinite, a2.isFinite, abs(a2) < 1, 1 + a1 + a2 > 0, 1 - a1 + a2 > 0 else { return nil }
          let same = (b2 == 1, Double(b0) == a2, Double(b1) == a1), want = s == 0 ? (true, true, false) : s == 2 ? (true, false, true) : s == 3 ? (false, false, false) : (true, true, true)
          guard same == want else { return nil }
        }
        return Data(d[at..<at + 80])
      }
    }
  }
}

// Some presets of the speaker protection leave values out, and Apple's own Audio Unit then uses its defaults. They are read
// from that unit, through the public interface, with no sound playing. It runs in a program of its own, so it can fail alone
enum Values {
  static let format = "json-id-name-f32bits-v1", kind = 0x6c73_6d32  // lsm2
  private static func ids(_ r: [Range<Int>]) -> Set<Int> { Set(r.joined()) }
  static let base = ids(
    [0..<3, 1024..<1033, 2048..<2062, 21504..<21512, 22528..<22537, 23552..<23561, 1_048_576..<1_048_599, 1_049_600..<1_049_637, 1_050_624..<1_050_645, 1_051_648..<1_051_669]
      + (0..<15).map { 3072 + 1024 * $0..<3109 + 1024 * $0 } + (0..<3).map { 18432 + 1024 * $0..<18448 + 1024 * $0 } + (0..<8).map { 1_058_816 + 1024 * $0..<1_058_849 + 1024 * $0 })
  static let later = ids(
    [3..<4, 21512..<21513, 24576..<24584, 25600..<25604, 26624..<26628, 27648..<27652, 1_048_599..<1_048_604, 1_067_008..<1_067_020, 1_068_032..<1_068_044]
      + (0..<15).map { 3109 + 1024 * $0..<3125 + 1024 * $0 } + (0..<3).map { 18448 + 1024 * $0..<18450 + 1024 * $0 } + (0..<8).map { 1_058_849 + 1024 * $0..<1_058_850 + 1024 * $0 })

  private static func saved(_ effect: [String: Any]) throws -> (Data, Set<Int>) {
    guard let d = (effect["aupreset"] as? [String: Any])?["data"] as? Data, d.count >= 12 else { throw Speakers.unknown }
    func w(_ i: Int) -> Int { (0..<4).reduce(0) { $0 << 8 | Int(d[d.startIndex + i * 4 + $1]) } }
    guard w(0) == 0, w(1) == 0, case let n = w(2), n <= 16384, d.count == 12 + 8 * n, case let all = Set((0..<n).map { w(3 + 2 * $0) }), all.count == n else { throw Speakers.unknown }
    return (d, all)
  }

  static func collect(_ files: [String: Data], aid: String, build: String, unit: String, work: URL, program: String) throws -> (data: Data, versions: [Int])? {
    var out = [[String: Any]](), versions = Set<Int>()
    for name in files.keys.sorted() where name.hasSuffix(".austrip") {
      guard let strips = (try? Speakers.plist(files[name]!) as? [String: Any])?["strips"] as? [[String: Any]] else { continue }
      for effect in strips.flatMap({ $0["effects"] as? [[String: Any]] ?? [] }) where (effect["unit"] as? [String: Any])?["subtype"] as? Int == kind {
        let (preset, has) = try saved(effect), missing = base.subtracting(has), extra = has.subtracting(base)
        if missing.isEmpty { continue }
        guard extra.isSubset(of: later) else { throw Speakers.unknown }
        let ask = work.appendingPathComponent("speakers.ask"), answer = work.appendingPathComponent("speakers.answer")
        defer { try? FileManager.default.removeItem(at: ask); try? FileManager.default.removeItem(at: answer) }
        try PropertyListSerialization.data(fromPropertyList: ["path": name, "effect": effect, "files": files], format: .binary, options: 0).write(to: ask)
        try run(program, ["--speaker-values", ask.path, answer.path])
        guard let got = try JSONSerialization.jsonObject(with: Data(contentsOf: answer)) as? [String: Any], let list = got["published"] as? [[String: Any]], let version = got["unit_version"] as? Int,
          case let there = Set(list.compactMap { $0["id"] as? Int }), there.count == list.count, missing.isSubset(of: there), extra.isSubset(of: there),
          list.allSatisfy({ !missing.contains($0["id"] as! Int) || Float(bitPattern: UInt32($0["bits"] as? Int ?? 0x7f80_0000)).isFinite })
        else { throw Speakers.unknown }
        versions.insert(version)
        out.append(["strip": name, "preset_sha256": hex(SHA256.hash(data: preset)), "unit_version": version, "component_sha256": try sha256(Speakers.component), "published": list, "fill_ids": missing.sorted()])
      }
    }
    guard !out.isEmpty else { return nil }
    var h = SHA256()
    h.update(data: Data("aurora-lsm2-configuration-v1\0".utf8))
    for name in files.keys.sorted() {
      var size = Data(count: 8)
      size.set(files[name]!.count, 0, 8)
      h.update(data: Data((name + "\0").utf8) + size + files[name]!)
    }
    let all: [String: Any] = ["version": 2, "format": format, "aid": aid, "macos_build": build, "unit_id": unit, "configuration_sha256": hex(h.finalize()), "presets": out]
    return (try JSONSerialization.data(withJSONObject: all, options: [.sortedKeys, .withoutEscapingSlashes]), versions.sorted())
  }

  // The other program: --speaker-values QUESTION ANSWER
  static func main(_ a: [String]) -> Int32 {
    do {
      guard a.count == 2, let q = try Speakers.plist(Data(contentsOf: URL(fileURLWithPath: a[0]))) as? [String: Any], let path = q["path"] as? String, let effect = q["effect"] as? [String: Any], let files = q["files"] as? [String: Data] else { return 1 }
      try JSONSerialization.data(withJSONObject: try read(path, effect, files)).write(to: URL(fileURLWithPath: a[1]))
      return 0
    } catch { return 1 }
  }

  private static func read(_ path: String, _ effect: [String: Any], _ files: [String: Data]) throws -> [String: Any] {
    func check(_ e: OSStatus) throws { guard e == noErr else { throw Speakers.unknown } }
    guard let u = effect["unit"] as? [String: Any], let type = u["type"] as? Int, let maker = u["manufacturer"] as? Int, let preset = effect["aupreset"] else { throw Speakers.unknown }
    var about = AudioComponentDescription(componentType: UInt32(type), componentSubType: UInt32(kind), componentManufacturer: UInt32(maker), componentFlags: 0, componentFlagsMask: 0), known: UInt32 = 0
    var part = AudioComponentFindNext(nil, &about)
    if let part { try check(AudioComponentGetVersion(part, &known)) } else {
      guard let lib = dlopen(Speakers.component.path, RTLD_NOW), let make = dlsym(lib, "AULoudspeakerManagerV2Factory") else { throw Speakers.unknown }
      part = AudioComponentRegister(&about, "Speaker values" as CFString, 0, unsafeBitCast(make, to: AudioComponentFactoryFunction.self))
    }
    var made: AudioComponentInstance?
    guard let part else { throw Speakers.unknown }
    try check(AudioComponentInstanceNew(part, &made))
    guard let au = made else { throw Speakers.unknown }
    defer { AudioComponentInstanceDispose(au) }
    func set(_ id: Int, _ scope: Int, _ element: Int, list: Any) throws {
      var v: CFPropertyList = list as CFPropertyList
      try check(withUnsafePointer(to: &v) { AudioUnitSetProperty(au, UInt32(id), UInt32(scope), UInt32(element), $0, 8) })
    }
    try set(0, 0, 0, list: preset)
    if let d = files[String(path.dropLast(8)) + ".propstrip"], let boxes = (try Speakers.plist(d) as? [String: Any])?["Boxes"] as? [[String: Any]] {
      for p in boxes.filter({ ($0["Name"] as? String) == (effect["displayname"] as? String) }).flatMap({ $0["Properties"] as? [[String: Any]] ?? [] }) {
        guard let id = (p["Number"] ?? p["PropertyID"]) as? Int else { throw Speakers.unknown }
        let scope = p["Scope"] as? Int ?? 0, element = p["Element"] as? Int ?? 0
        if let n = p["UInt32"] as? Int {
          var v = UInt32(truncatingIfNeeded: n)
          try check(AudioUnitSetProperty(au, UInt32(id), UInt32(scope), UInt32(element), &v, 4))
        } else if var f = p["Path"] as? String {
          if f.hasPrefix(Speakers.tunings.path + "/") { f.removeFirst(Speakers.tunings.path.count + 1) }
          if !f.hasPrefix("AID"), !f.hasPrefix("Common/") { f = path.split(separator: "/")[0] + "/" + f }
          guard let d = files[f] else { throw Speakers.unknown }
          try set(id, scope, element, list: try Speakers.plist(d))
        } else { throw Speakers.unknown }
      }
    }
    var info: Unmanaged<CFPropertyList>?, size: UInt32 = 8
    try check(AudioUnitGetProperty(au, 0, 0, 0, &info, &size))
    let said = (info?.takeRetainedValue() as? [String: Any])?["auversion"] as? Int ?? 0
    guard said == 0 || known == 0 || said == Int(known) else { throw Speakers.unknown }
    try check(AudioUnitGetPropertyInfo(au, 3, 0, 0, &size, nil))
    guard size > 0, size % 4 == 0, size <= 65536 else { throw Speakers.unknown }
    var ids = [UInt32](repeating: 0, count: Int(size / 4))
    try check(AudioUnitGetProperty(au, 3, 0, 0, &ids, &size))
    let all = try ids.map { id -> [String: Any] in
      var p = AudioUnitParameterInfo(), n = UInt32(MemoryLayout<AudioUnitParameterInfo>.size), v: Float = 0
      try check(AudioUnitGetProperty(au, 4, 0, id, &p, &n))
      let long: Unmanaged<CFString>? = p.flags.contains(.flag_HasCFNameString) ? p.cfNameString : nil, mine = p.flags.contains(.flag_CFNameRelease)
      var name = withUnsafeBytes(of: p.name) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
      if let long { name = long.takeUnretainedValue() as String }
      if mine { long?.release(); if p.unit == .customUnit { p.unitName?.release() } }
      try check(AudioUnitGetParameter(au, id, 0, 0, &v))
      return ["id": Int(id), "name": name, "bits": Int(v.bitPattern)]
    }
    return ["unit_version": max(said, Int(known)), "published": all]
  }
}
