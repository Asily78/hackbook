// SPDX-License-Identifier: GPL-3.0-or-later
// Sends a made-up report. send FOLDER ADDRESS   (tests/report.mjs starts it)
import Foundation
@main struct Test {
  static func main() async throws {
    let a = CommandLine.arguments
    do {
      try await Sent(folder: URL(fileURLWithPath: a[1]), hackbook: "27.2", mac: "J815", macos: "27.3 (1A1)", words: "No sound, write to a@b.example.com").send(to: a[2])
      print("sent")
    } catch { print(error.localizedDescription) }
  }
}
