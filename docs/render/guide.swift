// SPDX-License-Identifier: GPL-3.0-or-later
// The moving guide of Setup as a film for the website. guide FONT OUT.mp4 | guide FONT FOLDER, one picture for each second
import AVFoundation
import SwiftUI
@main struct Film {
  @MainActor static func main() async throws {
    let film = Guide.from(Guide.steps.count)
    let a = CommandLine.arguments, to = URL(fileURLWithPath: a[2]), w = 1200, h = 1100
    CTFontManagerRegisterFontsForURL(URL(fileURLWithPath: a[1]) as CFURL, .process, nil)
    func draw(_ t: Double, _ scale: CGFloat) -> CGImage {
      let r = ImageRenderer(content: GuidePicture(time: t).frame(width: 480, height: 440).environment(\.colorScheme, .light)); r.scale = scale
      return r.cgImage!
    }
    if to.pathExtension != "mp4" {
      for i in 0..<Int(film) { try NSBitmapImageRep(cgImage: draw(Double(i) + 0.6, 1)).representation(using: .png, properties: [:])!.write(to: to.appendingPathComponent(String(format: "%02d.png", i))) }
      return
    }
    try? FileManager.default.removeItem(at: to)
    let out = try AVAssetWriter(outputURL: to, fileType: .mp4)
    let v = AVAssetWriterInput(mediaType: .video, outputSettings: [AVVideoCodecKey: AVVideoCodecType.h264, AVVideoWidthKey: w, AVVideoHeightKey: h, AVVideoCompressionPropertiesKey: [AVVideoAverageBitRateKey: 900_000, AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel]])
    let p = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: v, sourcePixelBufferAttributes: [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA, kCVPixelBufferWidthKey as String: w, kCVPixelBufferHeightKey as String: h])
    out.shouldOptimizeForNetworkUse = true; out.add(v); out.startWriting(); out.startSession(atSourceTime: .zero)
    for i in 0..<Int(film * 30) {
      while !v.isReadyForMoreMediaData { try await Task.sleep(nanoseconds: 2_000_000) }
      var b: CVPixelBuffer?; CVPixelBufferPoolCreatePixelBuffer(nil, p.pixelBufferPool!, &b); CVPixelBufferLockBaseAddress(b!, [])
      let c = CGContext(data: CVPixelBufferGetBaseAddress(b!), width: w, height: h, bitsPerComponent: 8, bytesPerRow: CVPixelBufferGetBytesPerRow(b!), space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)!
      autoreleasepool { c.draw(draw(Double(i) / 30, 2.5), in: CGRect(x: 0, y: 0, width: w, height: h)) }
      CVPixelBufferUnlockBaseAddress(b!, []); p.append(b!, withPresentationTime: CMTime(value: Int64(i), timescale: 30))
    }
    v.markAsFinished(); await out.finishWriting()
    if out.status != .completed { print(out.error as Any); exit(1) }
  }
}
