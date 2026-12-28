// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI
@main struct Icon {
  @MainActor static func main() {
    let v = ZStack {
      RoundedRectangle(cornerRadius: 185, style: .continuous).fill(Color(hex: 0xF0F4F9)).frame(width: 824, height: 824)
      Cookie().fill(Color.primary1).frame(width: 600, height: 600)
      Image(systemName: "laptopcomputer").font(.system(size: 270, weight: .medium)).foregroundColor(.white)
    }.frame(width: 1024, height: 1024)
    let r = ImageRenderer(content: v)
    try! NSBitmapImageRep(cgImage: r.cgImage!).representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
  }
}
