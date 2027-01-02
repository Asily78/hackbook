// SPDX-License-Identifier: GPL-3.0-or-later
// Hackbook Setup. The pages, and the order of the work. The work itself is in System.swift (as the user) and Job.swift (as an administrator).
import IOKit.ps
import SwiftUI

enum Page { case welcome, size, ready, work, done, home, ask, report, problem }
enum Action: String {
  case update, report, remove
  var title: String { switch self { case .update: "Update GooglebookOS?"; case .report: "Get the last start report?"; case .remove: "Delete GooglebookOS?" } }
  var text: String {
    switch self {
    case .update: "Setup copies the newer files of this app. Everything you saved in GooglebookOS stays."
    case .report: "It says how far GooglebookOS came at its last start. It is saved on this Mac. Nothing is sent unless you choose to."
    case .remove: "GooglebookOS and everything saved in it is deleted, and macOS gets the space back. This cannot be undone."
    }
  }
  var button: String { switch self { case .update: "Update"; case .report: "Get the report"; case .remove: "Delete" } }
  var icon: String { switch self { case .update: "arrow.triangle.2.circlepath"; case .report: "doc.text"; case .remove: "trash" } }
}

// Where the files of this app are
enum Here {
  static let resources = Bundle.main.resourceURL!
  static let parts = resources.appendingPathComponent("Parts"), tools = resources.appendingPathComponent("Tools"), finish = resources.appendingPathComponent(Startup.app)
  static let reports = System.home.appendingPathComponent("Reports")
  static func system(_ pack: Pack) -> System { System(folder: System.home.appendingPathComponent("system"), parts: parts, tools: tools, pack: pack) }
  static var plugged: Bool {
    let from = IOPSCopyPowerSourcesInfo().map { IOPSGetProvidingPowerSourceType($0.takeRetainedValue())?.takeUnretainedValue() as String? } ?? nil
    return from == kIOPMACPowerKey
  }
  static func free() -> Int { (try? System.home.deletingLastPathComponent().resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]).volumeAvailableCapacityForImportantUsage).map(Int.init) ?? 0 }
}

@MainActor final class Model: ObservableObject {
  @Published var page = Page.welcome
  @Published var checks: [Check] = []
  @Published var action = Action.update
  @Published var password = ""
  @Published var wrong = ""  // Why the password was not taken
  @Published var error = ""
  @Published var busy = false
  @Published var step = 0
  @Published var part = 0.0
  @Published var size = Double(Space.least)
  @Published var agreed = false
  @Published var made: Made?
  @Published var send = false  // Never ticked at first
  @Published var sent = false
  @Published var words = ""
  var folder: URL?  // The report that was just made
  var mac: Mac?, pack: Pack?, space: Space?
  private var task: Task<Void, Never>?
  struct Check { let icon, name, text: String; var ok = true }

  // The parts of the work and how long each takes, about, on a line of 100 Mbit/s
  static let steps: [(name: String, share: Double)] = [
    ("Downloading GooglebookOS", 0.6), ("Unpacking the system", 0.05), ("Adding the drivers for this Mac", 0.03),
    ("Checking macOS and the files", 0.04), ("Making room next to macOS", 0.04), ("Preparing the startup disk", 0.08), ("Copying the system", 0.16),
  ]
  static let wait = "Leave your Mac on. While macOS makes room, the screen and the pointer can stand still for some minutes. That is normal."
  var total: Double { min(1, Model.steps.prefix(step).reduce(0) { $0 + $1.share } + Model.steps[step].share * part) }
  var tried: Bool { mac.flatMap { m in pack?.tried(m) } ?? true }
  var newer: Bool { made != nil && made?.version != pack?.version }
  var fine: Bool { !checks.isEmpty && checks.allSatisfy(\.ok) }

  func begin() { made = Job.made(); if made?.version == nil { made = nil } else { page = .home }; look() }
  func look() {
    guard !busy else { return }
    Task {
      let (mac, pack, checks) = await Task.detached { Model.check() }.value
      (self.mac, self.pack, self.checks) = (mac, pack, checks)
      if space == nil, let mac { space = Space(mac); size = Double(max(Space.least, space!.suggested)) }
    }
  }
  nonisolated static func check() -> (Mac?, Pack?, [Check]) {
    let mac = try? Mac.here(), pack = try? Pack.read(Here.parts), right = mac.map { m in pack?.fits(m) == true } ?? false
    let own = mac.flatMap { m in m.kind?.own(m.system) } ?? true, need = System.room + (own ? 0 : Apple.room)
    let space = mac.map(Space.init), free = Here.free(), room = free >= need && space?.fits == true, plugged = Here.plugged
    let missing = max(space?.missing ?? 0, (need - free + GB - 1) / GB)
    return (mac, pack, [
      Check(icon: "laptopcomputer", name: "This Mac", text: right ? mac!.kind?.name ?? mac!.model : mac.map { pack?.boards.contains($0.board) == true } == true ? "macOS 27 is needed" : "Hackbook has no support for this Mac yet", ok: right),
      Check(icon: "internaldrive", name: "Space", text: room ? "\(space!.most) GB can go to GooglebookOS" : "Free \(missing) GB more on this Mac. macOS keeps a part of the free space for itself", ok: room),
      Check(icon: "powerplug", name: "Power", text: plugged ? "Plugged in" : "Plug in your Mac", ok: plugged),
      Check(icon: "wifi", name: "Internet", text: own ? "Setup downloads 7.7 GB from Google" : "Setup downloads 7.7 GB from Google and 1.3 GB from Apple"),
    ])
  }

  func check(then: @escaping () -> Void) {  // The password, before a long download
    let p = password
    (busy, wrong) = (true, "")
    Task {
      do { try await Task.detached { try Job.allowed(p) }.value; busy = false; then() } catch { (busy, wrong, password) = (false, error.localizedDescription, "") }
    }
  }
  private func show(_ step: Int, _ part: Double) {
    if step != self.step || abs(part - self.part) > 0.001 || part >= 1 { (self.step, self.part) = (step, part) }
  }
  private nonisolated func tell(_ step: Int, _ part: Double) { DispatchQueue.main.async { MainActor.assumeIsolated { self.show(step, part) } } }

  func install() { work("Installing GooglebookOS") { [self] password, pack, mac in
    let data = Int(size) * GB, agreed = agreed, system = Here.system(pack), first = mac.kind?.own(mac.system) ?? true ? 0 : 0.15  // Of the download
    if first > 0 { try await away { try Apple.it.get(board: mac.board, to: system.folder.appendingPathComponent(System.apple)) { self.tell(0, first * $0) } } }
    try await away { try system.make(mac: mac, preboot: Source.folder("Preboot")) { self.tell($0, $0 == 0 ? first + (1 - first) * $1 : $1) } }
    step = 3; part = 0
    let disk = try Mac.plist(try run(Disk.tool, ["info", "-plist", "/"]))
    guard let container = disk["APFSContainerReference"] as? String else { throw Problem("Setup could not find the disk of macOS.") }
    try await administrator("install", Job(container: container, data: data, system: system.folder.path, parts: Here.parts.path, user: NSUserName(), finish: Here.finish.path, agreed: agreed), password)
    system.clean()
    page = .done
  } }
  private func update() { work("Updating GooglebookOS") { [self] password, pack, mac in
    let system = Here.system(pack)
    if system.light { system.clean(); try await away { try system.ours(mac: mac, preboot: Source.folder("Preboot")) { self.tell(2, $0) } } } else {
      try await away { try system.make(mac: mac, preboot: Source.folder("Preboot")) { self.tell($0, $1) } }
    }
    try await administrator("update", Job(container: "", data: 0, system: system.folder.path, parts: Here.parts.path, user: NSUserName(), finish: Here.finish.path, agreed: true), password)
    system.clean()
    page = await Task.detached { Job.made().flatMap { m in try? Disk.of(partition: m.macos) }.flatMap { d in Job.made().flatMap { m in try? Startup.of(container: d.container(d.part(m.boot))).waits() } } ?? false }.value ? .done : .home  // The last step comes next, if it is still to do
  } }
  func act() {  // From the page that asks
    let p = password
    switch action {
    case .update: check { self.update() }
    case .report:
      let to = Model.next()
      small { try Model.report(p, to) } then: {
        if Sent.place.isEmpty { NSWorkspace.shared.open(Here.reports) } else { (self.folder, self.send, self.sent, self.words, self.page) = (to, false, false, "", .report) }
      }
    case .remove: small { try Job.asAdministrator(["remove", NSUserName()], password: p) } then: {}
    }
  }
  func sendReport() {
    guard send, !busy, let folder else { return }
    (busy, wrong) = (true, "")
    let version = made?.version ?? "", board = mac?.board ?? "", system = mac.map { "\($0.system) (\($0.build))" } ?? "", words = words
    Task {
      do { try await Sent(folder: folder, hackbook: version, mac: board, macos: system, words: words).send(); sent = true } catch { wrong = error.localizedDescription }
      busy = false
    }
  }
  nonisolated static func next() -> URL {
    let day = DateFormatter()
    day.dateFormat = "yyyy-MM-dd HH.mm"
    return Here.reports.appendingPathComponent(day.string(from: Date()))
  }
  nonisolated static func report(_ password: String, _ to: URL) throws {
    let all = try Job.asAdministrator(["report"], password: password).filter { $0.hasPrefix("=") }.compactMap { Data(base64Encoded: String($0.dropFirst())) }
    try FileManager.default.createDirectory(at: to, withIntermediateDirectories: true)
    for (n, d) in zip(["Loader.txt", "GooglebookOS.txt"], all) { try (d.isEmpty ? Data("Nothing was written here.\n".utf8) : d).write(to: to.appendingPathComponent(n)) }
  }
  private func small(_ work: @escaping @Sendable () throws -> Void, then: @escaping () -> Void) {
    (busy, wrong) = (true, "")
    Task {
      defer { busy = false }
      do {
        try await Task.detached { try work() }.value
        (password, made) = ("", Job.made())
        page = made == nil ? .welcome : .home
        then()
        if made == nil { space = nil; busy = false; look() }
      } catch let e as Job.Wrong { (wrong, password) = (e.localizedDescription, "") } catch { fail(error) }
    }
  }
  private func fail(_ e: Error) { (password, error, page, made) = ("", e.localizedDescription, .problem, Job.made().flatMap { $0.version == nil ? nil : $0 }) }

  func work(_ reason: String, _ body: @escaping (String, Pack, Mac) async throws -> Void) {
    guard let mac, let pack else { return }
    let p = password
    (page, step, part, busy, password) = (.work, action == .update && made != nil ? 2 : 0, 0, true, "")
    task = Task {
      let awake = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleSystemSleepDisabled], reason: reason)
      defer { ProcessInfo.processInfo.endActivity(awake); busy = false }
      do { try await body(p, pack, mac); made = Job.made() } catch is CancellationError { page = made == nil ? .ready : .home } catch { fail(error) }
    }
  }
  var canStop: Bool { step < 3 }  // Later it is not stopped halfway. A copy that fails takes the new partitions back by itself
  func stop() { task?.cancel() }
  private nonisolated func away(_ work: @escaping @Sendable () throws -> Void) async throws {
    let t = Task.detached { try work() }
    try await withTaskCancellationHandler { try await t.value } onCancel: { t.cancel() }
  }
  private func administrator(_ what: String, _ job: Job, _ password: String) async throws {
    let file = System.home.appendingPathComponent("job.json")
    try JSONEncoder().encode(job).write(to: file)
    let watch = Task.detached {
      while !Task.isCancelled {
        let x = String(decoding: (try? Data(contentsOf: Job.report())) ?? Data(), as: UTF8.self).split(separator: " ").compactMap { Double($0) }
        if x.count == 2 { self.tell(3 + Int(x[0]), min(1, x[1])) }
        try? await Task.sleep(nanoseconds: 300_000_000)
      }
    }
    defer { watch.cancel(); try? FileManager.default.removeItem(at: file) }
    _ = try await Task.detached { try Job.asAdministrator([what, file.path], password: password) }.value
  }
}

struct Main: View {
  @ObservedObject var m: Model
  var picture = false  // Text fields cannot be drawn into a picture
  var moment: Double? = nil
  @FocusState private var typing: Bool

  var body: some View {
    VStack(spacing: 0) {
      if m.page == .done { GuidePage(time: moment).padding(.horizontal, 36).padding(.top, 40).frame(maxHeight: .infinity, alignment: .top) } else { HStack(alignment: .top, spacing: 48) {
        VStack(alignment: .leading, spacing: 0) {
          Image(systemName: icon).font(.system(size: 30, weight: .medium)).foregroundColor(m.page == .problem ? .bad : .onContainer).frame(width: 84, height: 84)
            .background(Cookie().fill(m.page == .problem ? Color.badContainer : .container)).padding(.bottom, 26).accessibilityHidden(true)
          Text(title).font(.text(38)).foregroundColor(.on).fixedSize(horizontal: false, vertical: true).accessibilityAddTraits(.isHeader)
          Text(text).font(.text(16)).foregroundColor(.variant).lineSpacing(4).padding(.top, 14).fixedSize(horizontal: false, vertical: true)
        }.frame(width: 330, alignment: .topLeading)
        VStack(alignment: .leading, spacing: 18) { content }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: m.page == .work ? .center : .topLeading)
      }.padding(.horizontal, 48).padding(.top, 44).frame(maxHeight: .infinity, alignment: .top) }
      HStack(spacing: 8) { buttons }.padding(.horizontal, 40).padding(.bottom, 32).frame(height: 88, alignment: .bottom)
    }.frame(width: 940, height: 620).background(Color.low)
  }
  var icon: String {
    switch m.page {
    case .welcome, .home: "laptopcomputer"
    case .size: "internaldrive"
    case .ready: "arrow.down.to.line"
    case .work: "gearshape"
    case .done: "power"
    case .ask: m.action.icon
    case .report: m.sent ? "checkmark" : "doc.text"
    case .problem: "exclamationmark"
    }
  }
  var title: String {
    switch m.page {
    case .welcome: "Turn your Mac into a Googlebook"
    case .size: "How much space?"
    case .ready: "Ready to install"
    case .work: m.made == nil ? "Installing GooglebookOS" : "Updating GooglebookOS"
    case .done: "One last step"
    case .home: "GooglebookOS is on this Mac"
    case .ask: m.action.title
    case .report: m.sent ? "Thank you" : "The report is ready"
    case .problem: "That did not work"
    }
  }
  var text: String {
    switch m.page {
    case .welcome: "GooglebookOS gets its own part of the disk and starts directly on your Mac. macOS and your files stay as they are."
    case .size: "This is for your apps and files in GooglebookOS. The system takes 12 GB more. The size cannot be changed later."
    case .ready: "Setup downloads GooglebookOS from Google, adds the drivers for this Mac and prepares the disk."
    case .work: (m.canStop ? "You can keep using your Mac. " : "") + (m.mac?.kind?.size == 0 ? "Leave it plugged in." : "Leave it plugged in and the lid open.")
    case .done: ""
    case .home: m.newer ? "A newer version is in this app." : "Hold the power button when you turn on your Mac to choose a system."
    case .ask: m.action.text
    case .report: m.sent ? "The report was sent." : "It is saved on this Mac. You can also send it, so that we can find out what went wrong."
    case .problem: m.error
    }
  }
  var secret: some View {
    VStack(alignment: .leading, spacing: 6) {
      Group {
        if picture { Color.clear } else {
          SecureField("", text: $m.password).textFieldStyle(.plain).font(.text(16)).focused($typing).disabled(m.busy).onAppear { typing = true }.accessibilityLabel("Mac password")
        }
      }.padding(.horizontal, 16).frame(width: 300, height: 54)
        .overlay(RoundedRectangle(cornerRadius: 6).stroke(!m.wrong.isEmpty ? Color.bad : typing || picture ? .primary1 : .outline, lineWidth: typing || picture || !m.wrong.isEmpty ? 2 : 1))
        .overlay(Text("Mac password").font(.text(12)).foregroundColor(!m.wrong.isEmpty ? .bad : typing || picture ? .primary1 : .variant).padding(.horizontal, 4).background(Color.low).offset(x: 12, y: -8).accessibilityHidden(true), alignment: .topLeading)
      Text(m.wrong.isEmpty ? " " : m.wrong).font(.text(12)).foregroundColor(.bad).padding(.leading, 16).fixedSize(horizontal: false, vertical: true)
    }.padding(.top, 8)
  }
  @ViewBuilder var content: some View {
    switch m.page {
    case .welcome:
      if m.checks.isEmpty { ProgressView().controlSize(.small) } else { Rows(items: m.checks) { Line(icon: $0.icon, name: $0.name, text: $0.text, good: $0.ok) } }
    case .size:
      HStack(alignment: .firstTextBaseline, spacing: 8) { Text("\(Int(m.size))").font(.text(76)).monospacedDigit(); Text("GB").font(.text(24)).foregroundColor(.variant) }.foregroundColor(.on)
      SizeBar(value: $m.size, least: Double(Space.least), most: Double(max(Space.least + Space.step, m.space?.most ?? 0)), step: Double(Space.step)).disabled((m.space?.most ?? 0) <= Space.least)
      HStack { Text("\(Space.least) GB"); Spacer(); Text("\(m.space?.most ?? 0) GB") }.font(.text(13)).foregroundColor(.variant)
    case .ready:
      Button { m.agreed.toggle() } label: {
        HStack(alignment: .top, spacing: 14) {
          Image(systemName: m.agreed ? "checkmark.square.fill" : "square").font(.system(size: 20)).foregroundColor(m.agreed ? .primary1 : .variant)
          Text(m.tried ? Main.terms : Main.terms + (m.pack?.known(m.mac) == false ? " Nobody has started Hackbook on this model yet. It may show a black screen, and some parts may not work. Its speakers stay off." : " Nobody has tried your version of macOS yet.")).font(.text(14)).foregroundColor(.on).lineSpacing(3).multilineTextAlignment(.leading).fixedSize(horizontal: false, vertical: true)
        }.padding(18).frame(maxWidth: .infinity, alignment: .leading).background(RoundedRectangle(cornerRadius: 20, style: .continuous).fill(.white)).contentShape(Rectangle())
      }.buttonStyle(.plain).disabled(m.busy).accessibilityAddTraits(m.agreed ? .isSelected : [])
      secret
    case .work:
      Text("\(Int(m.total * 100))%").font(.text(64)).foregroundColor(.on).monospacedDigit()
      Progress(part: m.total)
      Text(Model.steps[m.step].name).font(.text(16)).foregroundColor(.variant)
      if m.step >= 3 { Text(Model.wait).font(.text(14)).foregroundColor(.variant).lineSpacing(3).fixedSize(horizontal: false, vertical: true) }
    case .done: EmptyView()
    case .home:
      Rows(items: [Action.update, .report, .remove]) { a in
        Button { (m.action, m.wrong, m.password, m.page) = (a, "", "", .ask) } label: {
          HStack { Line(icon: a.icon, name: a == .update ? "Update" : a == .report ? "Last start report" : "Delete GooglebookOS", text: a == .update ? (m.newer ? "Version \(m.pack?.version ?? "") is ready" : "This is the newest version in this app") : a == .report ? "If something does not work" : "Gives the space back to macOS"); Spacer(); Image(systemName: "chevron.right").foregroundColor(.variant) }.contentShape(Rectangle())
        }.buttonStyle(.plain)
      }
    case .ask:
      secret
      if m.busy { HStack(spacing: 12) { ProgressView().controlSize(.small); Text("One moment").font(.text(14)).foregroundColor(.variant) } }
    case .report:
      if !m.sent {
        Group {
          if picture { Text("What went wrong? (optional)").foregroundColor(.variant) } else { TextField("What went wrong? (optional)", text: $m.words, axis: .vertical).textFieldStyle(.plain).lineLimit(1...4).disabled(m.busy) }
        }.font(.text(16)).padding(16).frame(maxWidth: .infinity, alignment: .leading).overlay(RoundedRectangle(cornerRadius: 6).stroke(Color.outline, lineWidth: 1))
        Button { m.send.toggle() } label: {
          HStack(alignment: .top, spacing: 14) {
            Image(systemName: m.send ? "checkmark.square.fill" : "square").font(.system(size: 20)).foregroundColor(m.send ? .primary1 : .variant)
            Text(Main.sending).font(.text(14)).foregroundColor(.on).lineSpacing(3).multilineTextAlignment(.leading).fixedSize(horizontal: false, vertical: true)
          }.padding(18).frame(maxWidth: .infinity, alignment: .leading).background(RoundedRectangle(cornerRadius: 20, style: .continuous).fill(.white)).contentShape(Rectangle())
        }.buttonStyle(.plain).disabled(m.busy).accessibilityAddTraits(m.send ? .isSelected : [])
        Text(m.wrong.isEmpty ? " " : m.wrong).font(.text(12)).foregroundColor(.bad).fixedSize(horizontal: false, vertical: true)
      }
    case .problem: EmptyView()
    }
  }
  static let sending = "I want to send this report to the Hackbook project. It has the log of the last start, the model of my Mac, the versions of macOS and Hackbook, and what I wrote above. Setup took out the network names, addresses and serial numbers it recognised. Only the project can read it, and it is deleted after 90 days."
  static let terms = "GooglebookOS belongs to Google and is made for its own laptops. Google does not support this and its terms do not allow it. I use it only for myself and at my own risk, and I have a backup."
  @ViewBuilder var buttons: some View {
    switch m.page {
    case .welcome:
      Spacer()
      Button("Next") { m.page = .size }.buttonStyle(Pill()).keyboardShortcut(.defaultAction).disabled(!m.fine)
    case .size:
      Button("Back") { m.page = .welcome }.buttonStyle(Pill(kind: .text))
      Spacer()
      Button("Next") { m.page = .ready }.buttonStyle(Pill()).keyboardShortcut(.defaultAction)
    case .ready:
      Button("Back") { m.page = .size }.buttonStyle(Pill(kind: .text)).disabled(m.busy)
      Spacer()
      Button("Install") { m.check { m.install() } }.buttonStyle(Pill()).keyboardShortcut(.defaultAction).disabled(m.busy || m.password.isEmpty || !m.agreed)
    case .work:
      Spacer()
      if m.canStop { Button("Pause") { m.stop() }.buttonStyle(Pill(kind: .text)) }
    case .done, .home:
      if m.page == .home { Button("How to start it") { m.page = .done }.buttonStyle(Pill(kind: .text)) } else { Button("Back") { m.page = .home }.buttonStyle(Pill(kind: .text)) }
      Spacer()
      Button("Close") { NSApp.terminate(nil) }.buttonStyle(Pill(kind: m.page == .done ? .filled : .tonal)).keyboardShortcut(.defaultAction)
    case .ask:
      Button("Back") { (m.password, m.page) = ("", m.made == nil ? .welcome : .home) }.buttonStyle(Pill(kind: .text)).disabled(m.busy)
      Spacer()
      Button(m.action.button) { m.act() }.buttonStyle(Pill(kind: m.action == .remove ? .danger : .filled)).keyboardShortcut(m.action == .remove ? nil : .defaultAction).disabled(m.busy || m.password.isEmpty)
    case .report:
      Button("Show the files") { NSWorkspace.shared.open(m.folder ?? Here.reports) }.buttonStyle(Pill(kind: .text))
      Spacer()
      if m.sent { Button("Close") { m.page = .home }.buttonStyle(Pill()).keyboardShortcut(.defaultAction) } else {
        Button("Not now") { (m.wrong, m.page) = ("", .home) }.buttonStyle(Pill(kind: .text)).disabled(m.busy)
        Button(m.busy ? "Sending" : "Send") { m.sendReport() }.buttonStyle(Pill()).disabled(m.busy || !m.send)
      }
    case .problem:
      Spacer()
      Button("Back") { m.page = m.made != nil ? .home : .welcome; m.look() }.buttonStyle(Pill()).keyboardShortcut(.defaultAction)
    }
  }
}
@main struct Setup: App {
  @StateObject private var m = Model()
  init() {
    let a = CommandLine.arguments
    if a.count > 1, a[1] == "--disk" { exit(Job.main(Array(a.dropFirst(2)))) }
    if a.count > 1, a[1] == "--speaker-values" { exit(Values.main(Array(a.dropFirst(2)))) }
    loadFonts()
    if a.count > 2, a[1] == "--pictures" { Setup.pictures(URL(fileURLWithPath: a[2])); exit(0) }
  }
  var body: some Scene {
    Window("Hackbook Setup", id: "main") {
      Main(m: m).preferredColorScheme(.light).onAppear { m.begin() }.onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in if m.page == .welcome { m.look() } }
    }.windowResizability(.contentSize).windowStyle(.hiddenTitleBar)
  }
  static func pictures(_ to: URL) {
    let m = Model()
    var moment: Double?
    func save(_ name: String) {
      let r = ImageRenderer(content: Main(m: m, picture: true, moment: moment).environment(\.colorScheme, .light))
      r.scale = 1
      try! NSBitmapImageRep(cgImage: r.cgImage!).representation(using: .png, properties: [:])!.write(to: to.appendingPathComponent(name + ".png"))
    }
    (m.mac, m.pack, m.checks) = Model.check()
    save("1-welcome")
    var big = Mac(); (big.current, big.minimum) = (494 * GB, 300 * GB)
    (m.space, m.size, m.page) = (Space(big), 64, .size); save("2-size")
    (m.page, m.agreed) = (.ready, true); save("3-ready")
    m.wrong = Job.Wrong().localizedDescription; save("3-wrong"); m.wrong = ""
    (m.page, m.step, m.part) = (.work, 0, 0.62); save("4-work")
    (m.step, m.part) = (4, 0); save("4-room")
    m.page = .done
    for i in Guide.steps.indices { moment = Guide.from(i) + Guide.still[i]; save("5-last-\(i + 1)") }
    (m.page, m.made) = (.home, Made(macos: "", boot: "", files: "", data: "", version: "0")); save("6-home")
    (m.page, m.action) = (.ask, .remove); save("7-delete")
    m.page = .report; save("7-report"); m.send = true; save("7-report-ticked"); m.sent = true; save("7-report-sent")
    (m.page, m.error) = (.problem, "The download stopped. Check the internet connection and try again. It goes on where it was."); save("8-problem")
  }
}
