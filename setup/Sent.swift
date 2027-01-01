// SPDX-License-Identifier: GPL-3.0-or-later
// Sends a last start report to the project, only after the person ticked that and clicked Send. report/worker.js takes it.
import Foundation

struct Sent: Codable {
  let hackbook, mac, macos, words: String
  let files: [String: String]

  static let place = "https://report.hackbook-report.workers.dev/"  // Empty: there is no such page, and the reports stay on this Mac
  static let most = 3 << 20
  var packed: Data { get throws { try (JSONEncoder().encode(self) as NSData).compressed(using: .zlib) as Data } }

  init(folder: URL, hackbook: String, mac: String, macos: String, words: String) throws {
    (self.hackbook, self.mac, self.macos) = (hackbook, mac, macos)
    self.words = Disk.clean(String(words.prefix(2000)))
    var all = [String: String]()
    for n in ["Loader.txt", "GooglebookOS.txt"] { all[n] = String(decoding: try Data(contentsOf: folder.appendingPathComponent(n)), as: UTF8.self) }
    files = all
  }
  func send(to place: String = Sent.place) async throws {
    let body = try packed
    guard body.count <= Sent.most, let url = URL(string: place) else { throw Problem("The report is too large to send.") }
    let settings = URLSessionConfiguration.ephemeral
    settings.timeoutIntervalForRequest = 30
    var r = URLRequest(url: url)
    r.httpMethod = "POST"
    r.setValue("application/octet-stream", forHTTPHeaderField: "Content-Type")
    r.setValue("Hackbook", forHTTPHeaderField: "User-Agent")
    guard let (_, answer) = try? await URLSession(configuration: settings).upload(for: r, from: body), (answer as? HTTPURLResponse)?.statusCode == 200 else {
      throw Problem("The report was not sent. Check the internet connection and try again.")
    }
  }
}
