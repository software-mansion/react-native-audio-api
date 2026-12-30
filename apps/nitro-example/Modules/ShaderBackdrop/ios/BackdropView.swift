internal import MetalKit
internal import QuartzCore
internal import UIKit
internal import simd

/// Draws the backdrop shader. Everything the app reports is eased or decayed here, per frame.
final class BackdropView: MTKView, MTKViewDelegate {
  private static let rippleCount = 8
  private static let rippleLifetime: Float = 2.5

  private let commandQueue: MTLCommandQueue
  private let pipeline: MTLRenderPipelineState
  private let startTime = CACurrentMediaTime()
  private var lastFrameTime = CACurrentMediaTime()

  private var pulseLevel: Float = 0
  /// Nil until the first frame, which starts at the target instead of drifting to it.
  private var mood: SIMD3<Float>?
  private var targetMood = SIMD3<Float>(0.25, 0, 0)
  /// x, y, start time, strength.
  private var ripples = [SIMD4<Float>](repeating: SIMD4(0, 0, -100, 0), count: rippleCount)
  private var nextRipple = 0

  init?(covering frame: CGRect) {
    guard let device = MTLCreateSystemDefaultDevice(),
      let queue = device.makeCommandQueue(),
      let library = try? device.makeLibrary(source: backdropShaderSource, options: nil)
    else { return nil }

    let descriptor = MTLRenderPipelineDescriptor()
    descriptor.vertexFunction = library.makeFunction(name: "backdropVertex")
    descriptor.fragmentFunction = library.makeFunction(name: "backdropFragment")
    descriptor.colorAttachments[0].pixelFormat = .bgra8Unorm
    guard let pipeline = try? device.makeRenderPipelineState(descriptor: descriptor) else { return nil }

    commandQueue = queue
    self.pipeline = pipeline
    super.init(frame: frame, device: device)
    colorPixelFormat = .bgra8Unorm
    preferredFramesPerSecond = 60
    isUserInteractionEnabled = false
    // Joining a window resets contentScaleFactor to the screen's, so layoutSubviews sizes the drawable.
    autoResizeDrawable = false
    delegate = self
  }

  @available(*, unavailable)
  required init(coder: NSCoder) {
    fatalError("init(coder:) is not supported")
  }

  /// Shows the first frame together with the app's first screen, not a few frames later.
  override func layoutSubviews() {
    super.layoutSubviews()
    // The image is all soft gradients: one pixel per point looks the same and costs a ninth.
    drawableSize = bounds.size
    guard mood == nil else { return }
    presentsWithTransaction = true
    draw()
    presentsWithTransaction = false
  }

  func pulse(_ strength: Float) {
    pulseLevel = max(pulseLevel, strength)
  }

  func ripple(x: Float, y: Float, strength: Float) {
    ripples[nextRipple] = SIMD4(x, y, elapsedTime, strength)
    nextRipple = (nextRipple + 1) % Self.rippleCount
  }

  func setMood(energy: Float, hue: Float, gloom: Float) {
    targetMood = SIMD3(energy, hue, gloom)
  }

  func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

  func draw(in view: MTKView) {
    let now = CACurrentMediaTime()
    let frameTime = Float(min(now - lastFrameTime, 0.1))
    lastFrameTime = now
    pulseLevel *= exp(-frameTime * 7)
    var mood = self.mood ?? targetMood
    mood += (targetMood - mood) * (1 - exp(-frameTime * 3))
    self.mood = mood

    guard let descriptor = currentRenderPassDescriptor,
      let drawable = currentDrawable,
      let buffer = commandQueue.makeCommandBuffer(),
      let encoder = buffer.makeRenderCommandEncoder(descriptor: descriptor)
    else { return }

    let time = elapsedTime
    var uniforms = [
      SIMD4(Float(drawableSize.width), Float(drawableSize.height), time, pulseLevel),
      SIMD4(mood.x, mood.y, mood.z, 0),
    ]
    uniforms += ripples.map { ripple in
      let age = time - ripple.z
      return SIMD4(ripple.x, ripple.y, age, age < Self.rippleLifetime ? ripple.w : 0)
    }

    encoder.setRenderPipelineState(pipeline)
    encoder.setFragmentBytes(
      &uniforms, length: MemoryLayout<SIMD4<Float>>.stride * uniforms.count, index: 0)
    encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
    encoder.endEncoding()
    if presentsWithTransaction {
      buffer.commit()
      buffer.waitUntilScheduled()
      drawable.present()
    } else {
      buffer.present(drawable)
      buffer.commit()
    }
  }

  private var elapsedTime: Float {
    Float(CACurrentMediaTime() - startTime)
  }
}
