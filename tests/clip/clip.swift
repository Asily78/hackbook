// SPDX-License-Identifier: GPL-3.0-or-later
// Makes the picture for system/video.c: one H.264 frame of moving colour and noise, and what macOS decodes from it. clip FOLDER
import AVFoundation
import VideoToolbox

let out = URL(fileURLWithPath: CommandLine.arguments[1]), w = 1920, h = 1080
var picture: CVPixelBuffer?
CVPixelBufferCreate(nil, w, h, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary, &picture)
let p = picture!
CVPixelBufferLockBaseAddress(p, [])
var seed: UInt32 = 5
for plane in 0..<2 {
  let base = CVPixelBufferGetBaseAddressOfPlane(p, plane)!.assumingMemoryBound(to: UInt8.self), row = CVPixelBufferGetBytesPerRowOfPlane(p, plane)
  for y in 0..<h >> plane {
    for x in 0..<w {
      seed = seed &* 1_103_515_245 &+ 12345
      base[y * row + x] = UInt8(plane == 0 ? 40 + (x * 3 + y * 2) / 40 + Int(seed >> 28) : 90 + x / 2 / 20 + y / 20 + Int(seed >> 30))
    }
  }
}
CVPixelBufferUnlockBaseAddress(p, [])

var session: VTCompressionSession?
VTCompressionSessionCreate(allocator: nil, width: Int32(w), height: Int32(h), codecType: kCMVideoCodecType_H264, encoderSpecification: nil, imageBufferAttributes: nil, compressedDataAllocator: nil, outputCallback: nil, refcon: nil, compressionSessionOut: &session)
VTSessionSetProperty(session!, key: kVTCompressionPropertyKey_ProfileLevel, value: kVTProfileLevel_H264_High_4_1)
VTSessionSetProperty(session!, key: kVTCompressionPropertyKey_AverageBitRate, value: 6_000_000 as CFNumber)
var frame: CMSampleBuffer?
VTCompressionSessionEncodeFrame(session!, imageBuffer: p, presentationTimeStamp: .zero, duration: .invalid, frameProperties: nil, infoFlagsOut: nil) { s, _, b in
  precondition(s == 0)
  frame = b
}
VTCompressionSessionCompleteFrames(session!, untilPresentationTimeStamp: .invalid)

let form = CMSampleBufferGetFormatDescription(frame!)!
for i in 0..<2 {
  var at: UnsafePointer<UInt8>?, n = 0
  CMVideoFormatDescriptionGetH264ParameterSetAtIndex(form, parameterSetIndex: i, parameterSetPointerOut: &at, parameterSetSizeOut: &n, parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil)
  try Data(bytes: at!, count: n).write(to: out.appendingPathComponent(["sps", "pps"][i]))
}
try CMSampleBufferGetDataBuffer(frame!)!.dataBytes().write(to: out.appendingPathComponent("frame"))

var back: VTDecompressionSession?
VTDecompressionSessionCreate(allocator: nil, formatDescription: form, decoderSpecification: nil, imageBufferAttributes: [kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange] as CFDictionary, outputCallback: nil, decompressionSessionOut: &back)
VTDecompressionSessionDecodeFrame(back!, sampleBuffer: frame!, flags: [], infoFlagsOut: nil) { s, _, b, _, _ in
  let b = b!
  CVPixelBufferLockBaseAddress(b, .readOnly)
  var all = Data()
  for plane in 0..<2 { for y in 0..<h >> plane { all.append(Data(bytes: CVPixelBufferGetBaseAddressOfPlane(b, plane)! + y * CVPixelBufferGetBytesPerRowOfPlane(b, plane), count: w)) } }
  try! all.write(to: out.appendingPathComponent("nv12"))
}
VTDecompressionSessionWaitForAsynchronousFrames(back!)
