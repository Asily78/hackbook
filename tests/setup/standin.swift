// SPDX-License-Identifier: GPL-3.0-or-later
// A small macOS with only what the startup volume needs, and a bless that only writes down what it was asked
import CryptoKit
import Foundation

func put(_ s: String, _ f: URL) throws { try FileManager.default.createDirectory(at: f.deletingLastPathComponent(), withIntermediateDirectories: true); try Data(s.utf8).write(to: f) }

func standIn(_ old: URL, build: String) throws -> Source {
  let fm = FileManager.default
  let restore = old.appendingPathComponent("preboot/restore")
  var parts: [String: Any] = [:]
  func apple(_ name: String, _ path: String, _ body: String, group: Bool = false, at: URL? = nil) throws {
    try put(body, at ?? restore.appendingPathComponent(path))
    parts[name] = ["Digest": Data(SHA384.hash(data: Data((group ? "part" : body).utf8))), "Info": ["Path": path, "IsFTAB": group] as [String: Any]] as [String: Any]
  }
  try apple("KernelCache", "kernelcache.release.x", "kernel")
  try apple("DCP", "Firmware/dcp.im4p", "screen")
  try put("0123IM4P\u{16}\u{4}aaaabody", restore.appendingPathComponent("Firmware/two.im4p"))
  parts["DCP2"] = ["Digest": Data(SHA384.hash(data: Data("0123IM4P\u{16}\u{4}bbbbbody".utf8))), "Info": ["Path": "Firmware/two.im4p", "Img4PayloadType": "bbbb"]] as [String: Any]
  try apple("Wireless1,A", "Firmware/ftab.bin", "radio", group: true)
  try apple("BaseSystem", "../Restore/1.dmg.aea", String(repeating: "recovery", count: 200_000), at: old.appendingPathComponent("recovery/" + Source.image))
  parts["iBEC"] = ["Digest": Data(count: 48), "Info": ["Path": "Firmware/not-here.im4p"]] as [String: Any]
  try put("boot", restore.appendingPathComponent("usr/standalone/bootcaches.plist"))
  try put("x", restore.appendingPathComponent("Bootability/A.framework/Versions/A/A"))
  try fm.createSymbolicLink(atPath: restore.appendingPathComponent("Bootability/A.framework/A").path, withDestinationPath: "Versions/A/A")
  try put("owners", old.appendingPathComponent("preboot/var/db/AdminUserRecoveryInfo.plist"))
  for n in ["usr/standalone/bootcaches.plist", "System/Library/CoreServices/PlatformSupport.plist", Startup.version] { try put("system " + n, old.appendingPathComponent("system/" + n)) }
  let list: [String: Any] = ["ProductBuildVersion": build, "BuildIdentities": [["Info": ["DeviceClass": "j813ap"], "Manifest": parts] as [String: Any]]]
  try PropertyListSerialization.data(fromPropertyList: list, format: .xml, options: 0).write(to: restore.appendingPathComponent("BuildManifest.plist"))
  return Source(system: old.appendingPathComponent("system"), preboot: old.appendingPathComponent("preboot"), recovery: old.appendingPathComponent("recovery"))
}

func pretend(_ work: URL) throws -> String {
  let bless = work.appendingPathComponent("bless"), asked = work.appendingPathComponent("asked"), no = work.appendingPathComponent("no"), chosen = work.appendingPathComponent("chosen")
  try put("#!/bin/sh\nif [ \"$1\" = --info ]; then cat '\(chosen.path)'; exit; fi\n[ ! -e '\(no.path)' ] || exit 1\n{ echo \"$*\"; cat; echo; } >> '\(asked.path)'\ncase $3 in /dev/*) echo $3 > '\(chosen.path)';; /) echo /dev/disk4s1s1 > '\(chosen.path)';; esac\n", bless)
  try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: bless.path)
  try put("/dev/disk4s1s1\n", chosen)
  return bless.path
}
