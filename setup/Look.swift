// SPDX-License-Identifier: GPL-3.0-or-later
// Material 3 on macOS: colors, letters, buttons, lists and the wavy progress bar.
import SwiftUI

extension Color {
  init(hex: UInt32) { self.init(red: Double(hex >> 16 & 255) / 255, green: Double(hex >> 8 & 255) / 255, blue: Double(hex & 255) / 255) }
  static let primary1 = Color(hex: 0x0B57D0), onPrimary = Color.white, container = Color(hex: 0xD3E3FD), onContainer = Color(hex: 0x0842A0)
  static let surface = Color(hex: 0xF8FAFD), low = Color(hex: 0xF0F4F9), high = Color(hex: 0xE9EEF6)
  static let on = Color(hex: 0x1F1F1F), variant = Color(hex: 0x444746), outline = Color(hex: 0x747775), bad = Color(hex: 0xB3261E), badContainer = Color(hex: 0xF9DEDC)
}
extension Font { static func text(_ size: CGFloat, _ w: Font.Weight = .regular) -> Font { .custom("Google Sans Flex", fixedSize: size).weight(w) } }

struct Pill: ButtonStyle {
  enum Kind { case filled, tonal, text, danger }
  var kind = Kind.filled
  func makeBody(configuration c: Configuration) -> some View { Face(kind: kind, c: c) }
  private final class Mouse: ObservableObject { @Published var over = false }
  private struct Face: View {
    let kind: Kind, c: ButtonStyleConfiguration
    @Environment(\.isEnabled) private var enabled
    @Environment(\.accessibilityReduceMotion) private var still
    @StateObject private var mouse = Mouse()
    private var over: Bool { mouse.over }
    var body: some View {
      let ink: Color = !enabled ? .on.opacity(0.38) : kind == .filled || kind == .danger ? .white : kind == .tonal ? .onContainer : .primary1
      let fill: Color = kind == .text ? .clear : !enabled ? .on.opacity(0.1) : kind == .filled ? .primary1 : kind == .danger ? .bad : .container
      let shape = RoundedRectangle(cornerRadius: c.isPressed ? 12 : 24, style: .continuous)  // It gets squarer while it is held
      c.label.font(.text(15, .medium)).foregroundColor(ink).lineLimit(1).fixedSize().padding(.horizontal, kind == .text ? 16 : 26).frame(height: 48)
        .background(shape.fill(fill)).overlay(shape.fill(ink.opacity(!enabled ? 0 : c.isPressed ? 0.12 : over ? 0.08 : 0)))
        .contentShape(shape).onHover { mouse.over = $0 }.animation(still ? nil : .spring(duration: 0.25), value: c.isPressed)
    }
  }
}

// Rows with a small gap, round at the outside
struct Rows<T, Row: View>: View {
  let items: [T]
  @ViewBuilder let row: (T) -> Row
  var body: some View {
    VStack(spacing: 2) {
      ForEach(items.indices, id: \.self) { i in
        let top: CGFloat = i == 0 ? 20 : 4, end: CGFloat = i == items.count - 1 ? 20 : 4
        row(items[i]).padding(.horizontal, 18).frame(maxWidth: .infinity, minHeight: 66, alignment: .leading)
          .background(Color.white).clipShape(UnevenRoundedRectangle(topLeadingRadius: top, bottomLeadingRadius: end, bottomTrailingRadius: end, topTrailingRadius: top, style: .continuous))
      }
    }
  }
}
struct Badge: View {
  let icon: String
  var good = true
  var body: some View { Image(systemName: icon).font(.system(size: 16, weight: .medium)).foregroundColor(good ? .onContainer : .bad).frame(width: 38, height: 38).background(Circle().fill(good ? Color.container : .badContainer)).accessibilityHidden(true) }
}
struct Line: View {
  let icon, name, text: String
  var good = true
  var body: some View {
    HStack(spacing: 16) {
      Badge(icon: icon, good: good)
      VStack(alignment: .leading, spacing: 3) {
        Text(name).font(.text(15, .medium)).foregroundColor(.on)
        Text(text).font(.text(13)).foregroundColor(good ? .variant : .bad).fixedSize(horizontal: false, vertical: true)
      }
    }.padding(.vertical, 11).accessibilityElement(children: .combine)
  }
}

struct Wave: Shape {
  var part: Double, phase: Double, height: Double
  var animatableData: Double { get { part } set { part = newValue } }
  func path(in r: CGRect) -> Path {
    var p = Path()
    let end = r.minX + r.width * part
    var x = r.minX
    while x <= end { let y = r.midY + sin((x - r.minX) / 40 * 2 * .pi + phase) * height; x == r.minX ? p.move(to: CGPoint(x: x, y: y)) : p.addLine(to: CGPoint(x: x, y: y)); x += 1 }
    return p
  }
}
struct Progress: View {
  let part: Double
  @Environment(\.accessibilityReduceMotion) private var still
  var body: some View {
    TimelineView(.animation(minimumInterval: 1 / 30, paused: still)) { t in
      GeometryReader { g in
        let x = min(1, max(0.01, part)), w = g.size.width
        Wave(part: x, phase: still ? 0 : -t.date.timeIntervalSinceReferenceDate.truncatingRemainder(dividingBy: 2) * .pi, height: x > 0.97 ? 0 : 3.5).stroke(Color.primary1, style: StrokeStyle(lineWidth: 5, lineCap: .round))
        if x < 0.97 { Capsule().fill(Color.container).frame(width: max(0, w * (1 - x) - 10), height: 5).position(x: w * x + 10 + max(0, w * (1 - x) - 10) / 2, y: g.size.height / 2) }
        Circle().fill(Color.primary1).frame(width: 5, height: 5).position(x: w - 2.5, y: g.size.height / 2)
      }
    }.frame(height: 16).animation(still ? nil : .easeOut(duration: 0.4), value: part)
      .accessibilityElement().accessibilityLabel("Progress").accessibilityValue("\(Int(part * 100)) percent")
  }
}

// The soft shape behind the picture of a page
struct Cookie: Shape {
  func path(in r: CGRect) -> Path {
    var p = Path()
    for i in 0...360 {
      let a = Double(i) * .pi / 180, k = r.width / 2 * (0.93 + 0.07 * cos(9 * a)), q = CGPoint(x: r.midX + k * cos(a), y: r.midY + k * sin(a))
      i == 0 ? p.move(to: q) : p.addLine(to: q)
    }
    p.closeSubpath()
    return p
  }
}
func loadFonts() {
  guard let f = Bundle.main.url(forResource: "GoogleSansFlex", withExtension: "ttf") else { return }
  CTFontManagerRegisterFontsForURL(f as CFURL, .process, nil)
}

// A slider with steps: a thick line, a gap and an upright handle
struct SizeBar: View {
  @Binding var value: Double
  let least, most, step: Double
  @Environment(\.isEnabled) private var enabled
  var body: some View {
    GeometryReader { g in
      let w = g.size.width - 4, x = w * min(1, max(0, (value - least) / (most - least)))
      ZStack(alignment: .leading) {
        Capsule().fill(enabled ? Color.primary1 : .on.opacity(0.38)).frame(width: max(0, x - 6), height: 16)
        Capsule().fill(enabled ? Color.container : .on.opacity(0.1)).frame(width: max(0, w - x - 6), height: 16).offset(x: x + 10)
        Capsule().fill(enabled ? Color.primary1 : .on.opacity(0.38)).frame(width: 4, height: 44).offset(x: x)
      }.frame(maxHeight: .infinity).contentShape(Rectangle()).gesture(DragGesture(minimumDistance: 0).onChanged { d in
        value = least + (min(1, max(0, d.location.x / w)) * (most - least) / step).rounded() * step
      })
    }.frame(height: 44)
      .accessibilityElement().accessibilityLabel("Size").accessibilityValue("\(Int(value)) gigabytes")
      .accessibilityAdjustableAction { value = min(most, max(least, value + ($0 == .increment ? step : -step))) }
  }
}
