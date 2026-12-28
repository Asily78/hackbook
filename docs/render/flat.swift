// SPDX-License-Identifier: GPL-3.0-or-later
// The flat pictures the laptop needs: the letters on its keys and a background of our own. flat keys OUT FONT | flat wallpaper OUT
import AppKit
let a = CommandLine.arguments
func font(_ size: CGFloat) -> NSFont {
  let f = URL(fileURLWithPath: a.last!), d = (CTFontManagerCreateFontDescriptorsFromURL(f as CFURL) as! [NSFontDescriptor])[0]
  return NSFont(descriptor: d, size: size)!
}
func picture(_ w: Int, _ h: Int, _ draw: (CGContext) -> Void) {
  let r = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: w, pixelsHigh: h, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
  let g = NSGraphicsContext(bitmapImageRep: r)!; NSGraphicsContext.current = g; draw(g.cgContext); g.flushGraphics()
  try! r.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: a[2]))
}
func color(_ x: UInt32, _ o: CGFloat = 1) -> NSColor { NSColor(deviceRed: CGFloat(x >> 16 & 255) / 255, green: CGFloat(x >> 8 & 255) / 255, blue: CGFloat(x & 255) / 255, alpha: o) }
func glow(_ c: CGContext, _ x: CGFloat, _ y: CGFloat, _ r: CGFloat, _ k: UInt32, _ o: CGFloat) {
  let g = CGGradient(colorsSpace: nil, colors: [color(k, o).cgColor, color(k, o * 0.55).cgColor, color(k, 0).cgColor] as CFArray, locations: [0, 0.45, 1])!
  c.drawRadialGradient(g, startCenter: CGPoint(x: x, y: y), startRadius: 0, endCenter: CGPoint(x: x, y: y), endRadius: r, options: [])
}
func ground(_ c: CGContext, _ w: CGFloat, _ h: CGFloat) { // Long bent bands of colour on dark blue
  color(0x040818).setFill(); NSRect(x: 0, y: 0, width: w, height: h).fill()
  glow(c, w * 0.15, h * 0.1, w * 0.6, 0x1c3fb8, 0.9); glow(c, w * 0.95, h, w * 0.5, 0x3b1d8f, 0.8)
  c.setBlendMode(.screen)
  let bands: [(CGFloat, UInt32)] = [(0, 0x2f6bff), (0.05, 0x22b8ff), (0.10, 0x37e0b0), (0.15, 0xffc94a), (0.20, 0xff7a59), (0.25, 0xd45bff), (0.30, 0x5a4dff)]
  for (n, (at, k)) in bands.enumerated() { for i in 0..<46 {
    let u = CGFloat(i) / 45, p = NSBezierPath(), o = at + u * 0.07
    p.move(to: NSPoint(x: w * (-0.05 + o * 0.6), y: h * (-0.1)))
    p.curve(to: NSPoint(x: w * (0.70 + o * 1.3), y: h * 1.1), controlPoint1: NSPoint(x: w * (0.42 + o * 0.5), y: h * (0.05 + o * 0.4)), controlPoint2: NSPoint(x: w * (0.50 + o * 0.8), y: h * (0.55 - o * 0.5)))
    p.lineWidth = w * 0.006; color(k, 0.16 * sin(.pi * u) * (n % 6 == 0 ? 0.7 : 1)).setStroke(); p.stroke()
  } }
  c.setBlendMode(.normal)
}
switch a[1] {
case "keys":
  let u: CGFloat = 1.9, span = 14.5 * u, pitch: CGFloat = 1.86, k: CGFloat = 150
  picture(Int(span * k), Int(6 * pitch * k)) { c in
    color(0).setFill(); NSRect(x: 0, y: 0, width: span * k, height: 6 * pitch * k).fill()
    func put(_ t: String, _ x: CGFloat, _ y: CGFloat, _ size: CGFloat, _ side: CGFloat = 0) {  // Middle of the text in cm from the top left
      let s = NSAttributedString(string: t, attributes: [.font: font(size * k), .foregroundColor: NSColor.white]), z = s.size()
      s.draw(at: NSPoint(x: x * k - z.width * (0.5 + side / 2), y: (6 * pitch - y) * k - z.height / 2))
    }
    let rows = [["esc"] + (1...12).map { "F\($0)" } + [""], ["~\n`", "!\n1", "@\n2", "#\n3", "$\n4", "%\n5", "^\n6", "&\n7", "*\n8", "(\n9", ")\n0", "_\n-", "+\n=", "delete"], ["tab", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "{\n[", "}\n]", "|\n\\"], ["caps lock", "A", "S", "D", "F", "G", "H", "J", "K", "L", ":\n;", "\"\n'", "return"], ["shift", "Z", "X", "C", "V", "B", "N", "M", "<\n,", ">\n.", "?\n/", "shift"]]
    let wide: [(CGFloat, CGFloat)] = [(1.5, 1), (1, 1.5), (1.5, 1), (1.75, 1.75), (2.25, 2.25)]
    for (r, names) in rows.enumerated() { var x: CGFloat = 0; for (i, n) in names.enumerated() {
      let w = i == 0 ? wide[r].0 : i == names.count - 1 ? wide[r].1 : 1, y = (CGFloat(r) + 0.5) * pitch, m = (x + w / 2) * u, two = n.split(separator: "\n")
      if n.count > 2 && two.count == 1 { i == 0 ? put(n, x * u + 0.30, y + 0.45, 0.27, -1) : put(n, (x + w) * u - 0.30, y + 0.45, 0.27, 1) }
      else if two.count == 2 { put(String(two[0]), m, y - 0.30, 0.42); put(String(two[1]), m, y + 0.30, 0.42) }
      else { put(n, m, y + (r == 0 ? 0.42 : 0), r == 0 ? 0.24 : 0.56) }
      x += w
    } }
    let y = 5.5 * pitch
    for (n, x) in [("fn", 0.5), ("control", 1.5), ("option", 2.5), ("command", 3.625), ("command", 9.875), ("option", 11.0)] as [(String, CGFloat)] { put(n, x * u, y + 0.46, 0.25) }
    for (n, x) in [("⌃", 1.8), ("⌥", 2.8), ("⌘", 4.0), ("⌘", 9.5), ("⌥", 10.7)] as [(String, CGFloat)] { put(n, x * u, y - 0.42, 0.34) }
    for (n, x, d) in [("◀", 12.0, 0.45), ("▲", 13.0, -0.45), ("▼", 13.0, 0.45), ("▶", 14.0, 0.45)] as [(String, CGFloat, CGFloat)] { put(n, x * u, y + d, 0.17) }
  }
case "wallpaper": picture(2560, 1664) { c in ground(c, 2560, 1664) }
default: print("keys or wallpaper")
}
