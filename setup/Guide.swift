// SPDX-License-Identifier: GPL-3.0-or-later
// The last step as a moving picture: one flat laptop, and a camera that goes to what matters.
import SwiftUI

enum Guide {
  static let steps: [(name: String, text: String, time: Double)] = [
    ("Shut down your Mac", "Click the Apple logo at the top left and choose Shut Down. Wait until the screen is black.", 8),
    ("Hold the power button", "It is the last key at the top right. Press it and keep holding. Let go when the screen says “Loading startup options”.", 10),
    ("Choose Hackbook", "Click Hackbook, then Continue below it.", 7),
    ("Enter your Mac password", "It is the one you use in macOS. This allows GooglebookOS to start. The security of macOS stays as it is.", 8),
    ("Welcome to GooglebookOS", "Your Mac restarts by itself, and the first start takes a few minutes. To go back to macOS, hold the power button again and choose Macintosh HD.", 9),
  ]
  static let still = [5.6, 7.6, 5.0, 4.6, 5.0]  // The moment of each step that says most
  static let all = steps.reduce(0) { $0 + $1.time }
  static func from(_ i: Int) -> Double { steps[..<i].reduce(0) { $0 + $1.time } }
  static func at(_ t: Double) -> (Int, Double) {
    var t = t.truncatingRemainder(dividingBy: all)
    for (i, s) in steps.enumerated() { if t < s.time { return (i, t) }; t -= s.time }
    return (0, 0)
  }
}

struct GuidePage: View {
  var time: Double? = nil  // A fixed moment, for pictures
  private final class Place: ObservableObject { @Published var start = Date(); @Published var chosen = 0 }
  @StateObject private var place = Place()
  @Environment(\.accessibilityReduceMotion) private var still
  var body: some View {
    TimelineView(.animation(minimumInterval: 1 / 60, paused: still || time != nil)) { c in
      let t = time ?? (still ? Guide.from(place.chosen) + Guide.still[place.chosen] : max(0, c.date.timeIntervalSince(place.start)))
      let (now, _) = Guide.at(t)
      HStack(alignment: .top, spacing: 40) {
        VStack(alignment: .leading, spacing: 0) {
          Text("One last step").font(.text(38)).foregroundColor(.on).accessibilityAddTraits(.isHeader).padding(.bottom, 18)
          ForEach(Guide.steps.indices, id: \.self) { i in
            Button { (place.chosen, place.start) = (i, Date().addingTimeInterval(-Guide.from(i))) } label: { row(i, i == now) }.buttonStyle(.plain)
              .accessibilityElement().accessibilityLabel("Step \(i + 1). \(Guide.steps[i].name). \(Guide.steps[i].text)").accessibilityAddTraits(.isButton)
          }
        }.frame(width: 340, alignment: .topLeading).animation(still ? nil : .easeInOut(duration: 0.35), value: now)
        GuidePicture(time: t).frame(maxWidth: .infinity).frame(height: 440).clipShape(RoundedRectangle(cornerRadius: 28, style: .continuous)).accessibilityHidden(true)
      }
    }
  }
  func row(_ i: Int, _ on: Bool) -> some View {
    HStack(alignment: .top, spacing: 14) {
      Text("\(i + 1)").font(.text(14, .medium)).foregroundColor(on ? .white : .onContainer).frame(width: 30, height: 30).background(Circle().fill(on ? Color.primary1 : .container))
      VStack(alignment: .leading, spacing: 5) {
        Text(Guide.steps[i].name).font(.text(16, .medium)).foregroundColor(on ? .on : .variant).frame(height: 30)
        if on { Text(Guide.steps[i].text).font(.text(14)).foregroundColor(.variant).lineSpacing(3).fixedSize(horizontal: false, vertical: true).transition(.opacity) }
      }
      Spacer(minLength: 0)
    }.padding(.horizontal, 12).padding(.top, 8).padding(.bottom, on ? 14 : 8).background(RoundedRectangle(cornerRadius: 20, style: .continuous).fill(on ? Color.white : .clear)).contentShape(Rectangle())
  }
}

// The laptop lies open and flat: 480 wide, the screen from 0 to 312, the keys below it
struct GuidePicture: View {
  let time: Double
  typealias C = GraphicsContext
  static let power = CGPoint(x: 428, y: 344)
  // From 0 to 1 between two moments, soft at both ends
  func go(_ t: Double, _ a: Double, _ b: Double) -> Double { let x = min(1, max(0, (t - a) / (b - a))); return x * x * (3 - 2 * x) }
  func mix(_ a: CGPoint, _ b: CGPoint, _ k: Double) -> CGPoint { CGPoint(x: a.x + (b.x - a.x) * k, y: a.y + (b.y - a.y) * k) }
  func box(_ x: Double, _ y: Double, _ w: Double, _ h: Double, _ r: Double = 0) -> Path { Path(roundedRect: CGRect(x: x, y: y, width: w, height: h), cornerRadius: r, style: .continuous) }
  func say(_ c: C, _ s: String, _ size: Double, _ k: Color, _ x: Double, _ y: Double, _ a: UnitPoint = .center, _ w: Font.Weight = .regular) { c.draw(Text(s).font(.text(size, w)).foregroundColor(k), at: CGPoint(x: x, y: y), anchor: a) }

  var body: some View {
    Canvas { c, size in
      let (step, t) = Guide.at(time)
      ground(c, size, step, t)
      let (at, zoom) = camera(step, t), k = zoom * size.width / 480
      c.translateBy(x: size.width / 2, y: size.height / 2); c.scaleBy(x: k, y: k); c.translateBy(x: -at.x, y: -at.y)
      laptop(c, step, t)
    }
  }
  func camera(_ step: Int, _ t: Double) -> (CGPoint, Double) {
    let whole = CGPoint(x: 240, y: 205), menu = CGPoint(x: 158, y: 118), key = CGPoint(x: 392, y: 338)
    switch step {
    case 0: let k = go(t, 0.9, 2.0) - go(t, 5.9, 7.2); return (mix(whole, menu, k), 0.86 + 0.74 * k)
    case 1: let k = go(t, 0.3, 1.6) - go(t, 5.2, 6.6); return (mix(whole, key, k), 0.86 + 1.5 * k)
    case 3: let k = go(t, 0.5, 1.6) - go(t, 6.6, 7.8); return (mix(whole, CGPoint(x: 240, y: 156), k), 0.86 + 0.42 * k)
    default: return (whole, 0.86)
    }
  }
  func ground(_ c: C, _ size: CGSize, _ step: Int, _ t: Double) {
    let looks: [(UInt32, UInt32, UInt32)] = [(0xD3E3FD, 0xA8C7FA, 0xFFFFFF), (0xFEEFC3, 0xFDD663, 0xFFFFFF), (0xC4EED0, 0x6DD58C, 0xFFFFFF), (0xE9DDFF, 0xC58AF9, 0xFFFFFF), (0xD3E3FD, 0x7CACF8, 0xFFFFFF)]
    func paint(_ l: (UInt32, UInt32, UInt32), _ o: Double) {
      var c = c; c.opacity = o
      c.fill(Path(CGRect(origin: .zero, size: size)), with: .color(Color(hex: l.0)))
      for (x, y, r, turn, white) in [(0.08, 0.9, 210.0, 0.10, false), (0.95, 0.06, 170, -0.13, true)] as [(Double, Double, Double, Double, Bool)] {
        var d = c; d.translateBy(x: size.width * x, y: size.height * y); d.rotate(by: .radians(time * turn))
        d.opacity = o * (white ? 0.55 : 0.6); d.fill(Cookie().path(in: CGRect(x: -r, y: -r, width: 2 * r, height: 2 * r)), with: .color(Color(hex: white ? l.2 : l.1)))
      }
    }
    paint(looks[(step + 4) % 5], 1); paint(looks[step], go(t, 0, 0.7))
  }
  func laptop(_ c: C, _ step: Int, _ t: Double) {
    var s = c; s.addFilter(.shadow(color: .black.opacity(0.22), radius: 14, y: 8)); s.fill(box(0, 0, 480, 636, 20), with: .color(Color(hex: 0x3A4152)))
    c.fill(box(0, 0, 480, 314, 18), with: .color(Color(hex: 0x15171C))); c.fill(box(60, 312, 360, 7), with: .color(Color(hex: 0x0E1014)))
    var d = c; d.clip(to: box(9, 9, 462, 296, 11)); screen(d, step, t)
    c.fill(box(213, 4, 54, 15, 5), with: .color(Color(hex: 0x15171C))); c.fill(Path(ellipseIn: CGRect(x: 237.5, y: 9, width: 5, height: 5)), with: .color(Color(hex: 0x2B3550)))
    // The keys
    c.fill(box(32, 328, 416, 176, 9), with: .color(Color(hex: 0x272C38)))
    let ink = Color(hex: 0xC9D1E0), cap = Color(hex: 0x12141A)
    func key(_ x: Double, _ y: Double, _ w: Double, _ h: Double, _ s: String) { c.fill(box(x, y, w, h, 4.5), with: .color(cap)); if !s.isEmpty { say(c, s, s.count > 1 ? 6 : 10, ink, x + w / 2, y + h / 2) } }
    let names = ["esc F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12", "` 1 2 3 4 5 6 7 8 9 0 - = delete", "tab Q W E R T Y U I O P [ ] \\", "caps A S D F G H J K L ; ' return", "shift Z X C V B N M , . / shift"].map { $0.split(separator: " ").map(String.init) }
    let gap = 3.4
    for (r, row) in names.enumerated() {  // The first and the last key of a row take what is left
      let n = Double(row.count), room = r == 0 ? 377.0 : 408.0, wide = 25.0
      let ends: Double = r == 0 ? (room - gap * (n - 1)) / n : r == 1 || r == 2 ? room - (n - 1) * (wide + gap) : (room - (n - 2) * (wide + gap) - gap) / 2
      var x = 36.0
      for (i, s) in row.enumerated() {
        let end = r == 1 ? i == row.count - 1 : r == 2 ? i == 0 : i == 0 || i == row.count - 1, w = r == 0 || end ? ends : wide
        key(x, 332 + Double(r) * 28.4, w, 25, s); x += w + gap
      }
    }
    var x = 36.0
    for (w, s) in [(25.0, "fn"), (25, "⌃"), (25, "⌥"), (33, "⌘"), (143.6, ""), (33, "⌘"), (25, "⌥")] { key(x, 474, w, 26, s); x += w + 3.4 }
    key(x, 487.5, 21, 12.5, ""); key(x + 24.4, 474, 21, 12, ""); key(x + 24.4, 487.5, 21, 12.5, ""); key(x + 48.8, 487.5, 21, 12.5, "")
    c.stroke(box(152, 514, 176, 112, 8), with: .color(Color(hex: 0x272C38)), lineWidth: 1.2)
    button(c, step, t)
  }
  func button(_ c: C, _ step: Int, _ t: Double) {
    let p = Self.power, on = step == 1
    let down = on ? go(t, 1.9, 2.2) - go(t, 7.9, 8.2) : 0, near = on ? go(t, 1.2, 2.0) - go(t, 8.0, 8.7) : 0
    c.fill(box(p.x - 14, p.y - 12.5 + down, 30, 25, 4.5), with: .color(Color(hex: down > 0.5 ? 0x0B57D0 : 0x12141A)))
    c.stroke(Path(ellipseIn: CGRect(x: p.x - 7.5, y: p.y - 9 + down, width: 17, height: 18)), with: .color(Color(hex: down > 0.5 ? 0xD3E3FD : 0x49526A)), lineWidth: 1)
    guard on else { return }
    if t > 1 && t < 2 { let k = go(t, 1, 2); c.stroke(Path(ellipseIn: CGRect(x: p.x + 1 - 40 * k, y: p.y - 40 * k, width: 80 * k, height: 80 * k)), with: .color(Color(hex: 0xF9AB00).opacity(1 - k)), lineWidth: 3) }
    // Time runs while the button is held
    let part = min(1, max(0, (t - 2.2) / 5.2)), seen = on ? go(t, 2.0, 2.4) - go(t, 7.9, 8.4) : 0
    var r = c; r.opacity = seen; let q = CGPoint(x: p.x + 1, y: p.y)
    r.stroke(Path { $0.addArc(center: q, radius: 25, startAngle: .zero, endAngle: .degrees(360), clockwise: false) }, with: .color(.white.opacity(0.9)), lineWidth: 5.5)
    r.stroke(Path { $0.addArc(center: q, radius: 25, startAngle: .degrees(-90), endAngle: .degrees(-90 + 360 * part), clockwise: false) }, with: .color(.primary1), style: StrokeStyle(lineWidth: 5.5, lineCap: .round))
    // A finger from the lower right
    var f = c; f.opacity = min(1, near * 1.6); f.translateBy(x: p.x + 4 + (1 - near) * 40, y: p.y + 3 + (1 - near) * 46); f.rotate(by: .degrees(-32)); let z = 1.06 - 0.06 * down; f.scaleBy(x: z, y: z)
    var shade = f; shade.addFilter(.shadow(color: .black.opacity(0.3), radius: 5, x: 2, y: 4)); shade.fill(box(-10, -9, 20, 150, 10), with: .color(Color(hex: 0xF6C7A4)))
    f.fill(box(-6, -6, 12, 14, 6), with: .color(Color(hex: 0xFCE4D3)))
  }
  func pointer(_ c: C, _ p: CGPoint, _ click: Double) {
    if click > 0 && click < 1 { let r = 4 + 14 * click; c.stroke(Path(ellipseIn: CGRect(x: p.x - r, y: p.y - r, width: 2 * r, height: 2 * r)), with: .color(Color(hex: 0x4C8DF6).opacity(1 - click)), lineWidth: 2.5) }
    var d = c; d.translateBy(x: p.x, y: p.y); d.scaleBy(x: 1.15, y: 1.15)
    let a = Path { $0.move(to: .zero); for q in [(0.0, 14.0), (3.4, 11), (5.8, 16.2), (8.1, 15.2), (5.8, 10.2), (10, 10)] { $0.addLine(to: CGPoint(x: q.0, y: q.1)) }; $0.closeSubpath() }
    d.stroke(a, with: .color(.white), style: StrokeStyle(lineWidth: 2.4, lineJoin: .round)); d.fill(a, with: .color(.black))
  }
  func screen(_ c: C, _ step: Int, _ t: Double) {
    let full = Path(CGRect(x: 0, y: 0, width: 480, height: 314))
    c.fill(full, with: .color(.black))
    switch step {
    case 0:
      var d = c; d.opacity = 1 - go(t, 5.7, 6.3); mac(d, t)
    case 1:
      if t > 6.2 { var d = c; d.opacity = go(t, 6.2, 6.7) * (1 - go(t, 9.4, 9.9)); say(d, "Loading startup options…", 15, .white, 240, 250); d.fill(gear(CGPoint(x: 240, y: 150), 26, t * 0.8), with: .color(Color(hex: 0xC4C7C5)), style: FillStyle(eoFill: true)) }
    case 2: options(c, t)
    case 3: password(c, t)
    default: desktop(c, t)
    }
  }
  func gear(_ p: CGPoint, _ r: Double, _ turn: Double) -> Path {
    Path { q in
      for i in 0...180 { let a = Double(i) * .pi / 90, x = r * (0.88 + 0.12 * tanh(3 * cos(10 * a))), v = CGPoint(x: p.x + x * cos(a + turn), y: p.y + x * sin(a + turn)); i == 0 ? q.move(to: v) : q.addLine(to: v) }
      q.closeSubpath(); q.addEllipse(in: CGRect(x: p.x - r * 0.42, y: p.y - r * 0.42, width: r * 0.84, height: r * 0.84))
    }
  }
  func mac(_ c: C, _ t: Double) {
    let full = CGRect(x: 0, y: 0, width: 480, height: 314)
    c.fill(Path(full), with: .linearGradient(Gradient(colors: [Color(hex: 0x3D7BD9), Color(hex: 0x8FC3F5), Color(hex: 0xF3D9C4)]), startPoint: .zero, endPoint: CGPoint(x: 300, y: 314)))
    c.fill(Path { $0.move(to: CGPoint(x: 0, y: 235)); $0.addCurve(to: CGPoint(x: 480, y: 200), control1: CGPoint(x: 150, y: 150), control2: CGPoint(x: 300, y: 290)); $0.addLine(to: CGPoint(x: 480, y: 314)); $0.addLine(to: CGPoint(x: 0, y: 314)) }, with: .color(Color(hex: 0x2F62B5).opacity(0.55)))
    c.fill(box(0, 0, 480, 24), with: .color(.white.opacity(0.75)))
    let open = go(t, 2.7, 2.9)
    if open > 0 { c.fill(box(15, 10, 21, 13, 3), with: .color(.black.opacity(0.12 * open))) }
    c.draw(Text(Image(systemName: "apple.logo")).font(.system(size: 9.5)).foregroundColor(.black), at: CGPoint(x: 25.5, y: 16))
    for (s, x) in [("Finder", 42.0), ("File", 74), ("Edit", 95), ("View", 117)] { say(c, s, 8, .black, x, 16.5, .leading, s == "Finder" ? .bold : .regular) }
    c.fill(box(150, 268, 180, 32, 9), with: .color(.white.opacity(0.45)))
    for (i, k) in [0x4C8DF6, 0x34A853, 0xF9AB00, 0xEA4335, 0xA142F4, 0x9AA0A6].enumerated() { c.fill(box(156 + Double(i) * 28.6, 273, 22, 22, 5.5), with: .color(Color(hex: UInt32(k)))) }
    if open > 0 {
      var m = c; m.opacity *= open; var s = m; s.addFilter(.shadow(color: .black.opacity(0.3), radius: 6, y: 3)); s.fill(box(16, 27, 132, 134, 7), with: .color(Color(hex: 0xF6F7FA)))
      let hot = go(t, 4.0, 4.2)
      for (s, y) in [("About This Mac", 40.0), ("System Settings…", 62), ("App Store…", 79), ("Sleep", 101), ("Restart…", 118), ("Shut Down…", 143)] {
        let it = s == "Shut Down…"; if it { m.fill(box(20, 133.5, 124, 19, 5), with: .color(Color(hex: 0x0B57D0).opacity(hot))) }
        say(m, s, 9.5, it && hot > 0.5 ? .white : .black, 29, y, .leading)
      }
      for y in [51.0, 90, 130] { m.fill(box(27, y, 110, 0.7), with: .color(.black.opacity(0.15))) }
    }
    let logo = CGPoint(x: 26, y: 17), off = CGPoint(x: 74, y: 145)
    pointer(c, t < 3 ? mix(CGPoint(x: 230, y: 170), logo, go(t, 1.3, 2.5)) : mix(logo, off, go(t, 3.3, 4.2)), t < 3 ? (t - 2.6) / 0.5 : (t - 5.1) / 0.5)
  }
  func options(_ c: C, _ t: Double) {
    c.fill(Path(CGRect(x: 0, y: 0, width: 480, height: 314)), with: .color(Color(hex: 0x1B1C1F)))
    var c = c; c.opacity = go(t, 0.2, 0.8) * (1 - go(t, 6.3, 6.8))
    let picked = go(t, 2.7, 2.9), middle = CGPoint(x: 240, y: 128)
    if picked > 0 { c.fill(box(189, 74, 102, 118, 12), with: .color(.white.opacity(0.16 * picked))) }
    for (x, s) in [(120.0, "Macintosh HD"), (240, "Hackbook"), (360, "Options")] {
      if s == "Options" { c.fill(gear(CGPoint(x: x, y: 122), 28, 0), with: .color(Color(hex: 0xAEB4BE)), style: FillStyle(eoFill: true)) }
      else {
        c.fill(box(x - 31, 96, 62, 52, 8), with: .linearGradient(Gradient(colors: [Color(hex: 0xE3E6EB), Color(hex: 0xA9AFBA)]), startPoint: CGPoint(x: x, y: 96), endPoint: CGPoint(x: x, y: 148)))
        c.fill(box(x - 31, 134, 62, 14, 5), with: .color(Color(hex: 0x868D99))); c.fill(Path(ellipseIn: CGRect(x: x + 20, y: 139, width: 4, height: 4)), with: .color(Color(hex: 0x6DD58C)))
      }
      say(c, s, 12, .white, x, 172, .center, s == "Hackbook" ? .medium : .regular)
    }
    if picked > 0 { var b = c; b.opacity *= picked; b.fill(box(199, 204, 82, 25, 7), with: .color(Color(hex: t > 5.2 && t < 5.6 ? 0x0842A0 : 0x0B57D0))); say(b, "Continue", 12, .white, 240, 216.5, .center, .medium) }
    let go1 = go(t, 1.2, 2.4), next = CGPoint(x: 246, y: 219)
    pointer(c, t < 3.2 ? mix(CGPoint(x: 350, y: 260), middle, go1) : mix(middle, next, go(t, 3.7, 4.6)), t < 3.2 ? (t - 2.6) / 0.5 : (t - 5.2) / 0.5)
  }
  func password(_ c: C, _ t: Double) {
    c.fill(Path(CGRect(x: 0, y: 0, width: 480, height: 314)), with: .linearGradient(Gradient(colors: [Color(hex: 0x2B3245), Color(hex: 0x151922)]), startPoint: .zero, endPoint: CGPoint(x: 480, y: 314)))
    var c = c; c.opacity = go(t, 0.1, 0.7) * (1 - go(t, 7.0, 7.6))
    c.fill(box(112, 48, 256, 220, 18), with: .color(Color(hex: 0xF8FAFD)))
    let done = t > 5.4
    if done {
      say(c, "GooglebookOS is ready", 17, .on, 240, 200)
      c.fill(Cookie().path(in: CGRect(x: 206, y: 100, width: 68, height: 68)), with: .color(Color(hex: 0xC4EED0)))
      c.stroke(Path { $0.move(to: CGPoint(x: 226, y: 135)); $0.addLine(to: CGPoint(x: 236, y: 145)); $0.addLine(to: CGPoint(x: 255, y: 124)) }.trimmedPath(from: 0, to: go(t, 5.5, 6.0)), with: .color(Color(hex: 0x146C2E)), style: StrokeStyle(lineWidth: 5, lineCap: .round, lineJoin: .round))
      return
    }
    say(c, "Enter your Mac password", 16, .on, 240, 88)
    c.stroke(box(142, 118, 196, 38, 6), with: .color(.primary1), lineWidth: 2)
    let n = min(8, max(0, Int((t - 1.6) / 0.26)))
    for i in 0..<max(0, n) { c.fill(Path(ellipseIn: CGRect(x: 156 + Double(i) * 14, y: 133, width: 8, height: 8)), with: .color(.on)) }
    if n < 8, t.truncatingRemainder(dividingBy: 0.8) < 0.5 { c.fill(box(156 + Double(n) * 14, 127, 1.6, 20), with: .color(.primary1)) }
    c.fill(box(232, 206, 108, 36, 18), with: .color(Color(hex: t > 4.8 ? 0x0842A0 : 0x0B57D0))); say(c, "Continue", 13, .white, 286, 224, .center, .medium)
    pointer(c, mix(CGPoint(x: 350, y: 180), CGPoint(x: 290, y: 227), go(t, 3.8, 4.6)), (t - 4.8) / 0.5)
  }
  func desktop(_ c: C, _ t: Double) {
    // It starts, then the desktop is there
    let up = go(t, 2.2, 3.0)
    if up < 1 { var d = c; d.opacity = go(t, 0.2, 0.7) * (1 - up); for (i, k) in [0x4C8DF6, 0xEA4335, 0xF9AB00, 0x34A853].enumerated() { let y = 157 - 9 * max(0, sin(t * 5 - Double(i) * 0.7)); d.fill(Path(ellipseIn: CGRect(x: 205 + Double(i) * 20, y: y - 5, width: 10, height: 10)), with: .color(Color(hex: UInt32(k)))) } }
    guard up > 0 else { return }
    var d = c; d.opacity = up * (1 - go(t, 8.5, 9))
    d.fill(Path(CGRect(x: 0, y: 0, width: 480, height: 314)), with: .linearGradient(Gradient(colors: [Color(hex: 0x0B1B4D), Color(hex: 0x1C3FB8), Color(hex: 0x3B1D8F)]), startPoint: .zero, endPoint: CGPoint(x: 480, y: 314)))
    for (i, k) in [0x4C8DF6, 0x37E0B0, 0xFFC94A, 0xFF7A59, 0xD45BFF].enumerated() {
      let o = Double(i) * 26 + 6 * sin(t * 0.7 + Double(i))
      d.stroke(Path { $0.move(to: CGPoint(x: -20 + o, y: 330)); $0.addCurve(to: CGPoint(x: 330 + o * 1.3, y: -20), control1: CGPoint(x: 200 + o, y: 300 - o * 0.6), control2: CGPoint(x: 210 + o, y: 60)) }, with: .color(Color(hex: UInt32(k)).opacity(0.75)), style: StrokeStyle(lineWidth: 15, lineCap: .round))
    }
    d.fill(box(0, 279, 480, 36), with: .color(Color(hex: 0xF0F4F9)))
    for (i, k) in [0x4C8DF6, 0xEA4335, 0xF9AB00, 0x34A853, 0xA142F4, 0x12B5CB].enumerated() { let z = go(t, 2.9 + Double(i) * 0.1, 3.3 + Double(i) * 0.1); d.fill(Path(ellipseIn: CGRect(x: 178.5 + Double(i) * 23 - 8 * z, y: 291.5 - 8 * z, width: 16 * z, height: 16 * z)), with: .color(Color(hex: UInt32(k)))) }
    say(d, "9:41", 9, .on, 456, 291.5, .trailing, .medium)
    let w = go(t, 3.4, 4.0)
    if w > 0 { var e = d; e.opacity *= w; e.translateBy(x: 240, y: 145); e.scaleBy(x: 0.92 + 0.08 * w, y: 0.92 + 0.08 * w); e.fill(box(-104, -52, 208, 104, 22), with: .color(.white)); say(e, "Welcome", 30, .on, 0, -10); say(e, "Your Googlebook is ready", 12.5, .variant, 0, 22) }
  }
}
