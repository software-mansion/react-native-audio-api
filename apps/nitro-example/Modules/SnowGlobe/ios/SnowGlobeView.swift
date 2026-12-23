internal import CoreMotion
internal import MetalKit
internal import QuartzCore
internal import UIKit
internal import simd

/// Draws the snow globe shader. Everything the app and the sensors report is eased or decayed
/// here, per frame.
final class SnowGlobeView: MTKView, MTKViewDelegate {
  /// Pixels per point: the knob for GPU load. The cost grows with its square.
  private static let renderScale: CGFloat = 1.5
  /// Seconds for the whirl to fall to a third. The snow has settled after about three of them.
  private static let settleTime: Float = 2
  /// Movement in g, without gravity, where a shake starts and where it is at full strength.
  private static let shakeRange: ClosedRange<Float> = 0.8...3
  private static let shakeReportInterval = 0.1
  /// How far the view follows the phone's tilt, in radians per g.
  private static let tiltAmount = SIMD2<Float>(0.45, 0.22)
  private static let windowCount = 8
  private static let chimeCount = 16

  /// Hears shakes on the main thread, with a strength of 0–1.
  var onShake: ((Float) -> Void)?

  private let commandQueue: MTLCommandQueue
  private let pipeline: MTLRenderPipelineState
  private let motion = CMMotionManager()
  private let startTime = CACurrentMediaTime()
  private var lastFrameTime = CACurrentMediaTime()
  private var hasDrawn = false

  /// What the last shake left; the visible swirl catches up with it.
  private var stirred: Float = 0
  private var swirl: Float = 0
  private var spin: Float = 0
  private var fall: Float = 0

  private var speed: Float = 0
  private var targetSpeed: Float = 0
  private var keyAngle: Float = 0
  private var turn: Float = 0.3

  /// The way the phone is usually held, which is where the view is level.
  private var restingGravity: SIMD2<Float>?
  private var tilt = SIMD2<Float>()
  private var strongestShake: Float = 0
  private var lastShakeReport = 0.0

  private var chimes = [(window: Int, time: Double)](repeating: (0, -100), count: chimeCount)
  private var nextChime = 0

  init?(covering frame: CGRect) {
    guard let device = MTLCreateSystemDefaultDevice(),
      let queue = device.makeCommandQueue(),
      let library = try? device.makeLibrary(source: snowGlobeShaderSource, options: nil)
    else { return nil }

    let descriptor = MTLRenderPipelineDescriptor()
    descriptor.vertexFunction = library.makeFunction(name: "snowGlobeVertex")
    descriptor.fragmentFunction = library.makeFunction(name: "snowGlobeFragment")
    descriptor.colorAttachments[0].pixelFormat = .bgra8Unorm
    guard let pipeline = try? device.makeRenderPipelineState(descriptor: descriptor) else { return nil }

    commandQueue = queue
    self.pipeline = pipeline
    super.init(frame: frame, device: device)
    colorPixelFormat = .bgra8Unorm
    preferredFramesPerSecond = 60
    isUserInteractionEnabled = false
    contentScaleFactor = Self.renderScale
    delegate = self
    // Read once per frame. Without the sensors (the simulator) there is never a reading.
    motion.deviceMotionUpdateInterval = 1 / 60
    motion.startDeviceMotionUpdates()
  }

  @available(*, unavailable)
  required init(coder: NSCoder) {
    fatalError("init(coder:) is not supported")
  }

  deinit {
    motion.stopDeviceMotionUpdates()
  }

  /// Shows the first frame together with the app's screen, not a few frames later.
  override func layoutSubviews() {
    super.layoutSubviews()
    guard !hasDrawn else { return }
    hasDrawn = true
    presentsWithTransaction = true
    draw()
    presentsWithTransaction = false
  }

  func stir(_ strength: Float) {
    stirred = max(stirred, min(1, max(0, strength)))
  }

  func chime(pitch: Float, at time: Double) {
    // In this order the clamp also turns NaN into 0.
    let position = min(1, max(0, pitch))
    chimes[nextChime] = (min(Self.windowCount - 1, Int(position * Float(Self.windowCount))), time)
    nextChime = (nextChime + 1) % Self.chimeCount
  }

  func setSpeed(_ speed: Float) {
    targetSpeed = max(0, speed)
  }

  func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

  func draw(in view: MTKView) {
    let now = CACurrentMediaTime()
    let frameTime = Float(min(now - lastFrameTime, 0.1))
    lastFrameTime = now
    followMotion(now: now, frameTime: frameTime)

    stirred *= exp(-frameTime / Self.settleTime)
    swirl += (stirred - swirl) * (1 - exp(-frameTime * 9))
    spin += (0.07 + 3.4 * swirl) * frameTime
    // Whirling snow rises, and calm snow falls.
    fall += (0.11 - 0.85 * swirl * swirl) * frameTime

    speed += (targetSpeed - speed) * (1 - exp(-frameTime * 4))
    keyAngle = (keyAngle + speed * 1.5 * frameTime).truncatingRemainder(dividingBy: 2 * .pi)
    turn = (turn + speed * 0.22 * frameTime).truncatingRemainder(dividingBy: 2 * .pi)

    guard let descriptor = currentRenderPassDescriptor,
      let drawable = currentDrawable,
      let buffer = commandQueue.makeCommandBuffer(),
      let encoder = buffer.makeRenderCommandEncoder(descriptor: descriptor)
    else { return }

    let windows = windowLevels(at: now)
    var uniforms = [
      SIMD4(Float(drawableSize.width), Float(drawableSize.height), Float(now - startTime), swirl),
      SIMD4(tilt.x, tilt.y, keyAngle, turn),
      SIMD4(spin, fall, windows.max() ?? 0, 0),
      SIMD4(windows[0], windows[1], windows[2], windows[3]),
      SIMD4(windows[4], windows[5], windows[6], windows[7]),
    ]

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

  private func windowLevels(at now: Double) -> [Float] {
    var levels = [Float](repeating: 0, count: Self.windowCount)
    for chime in chimes {
      let age = Float(now - chime.time)
      guard age > 0 else { continue }
      levels[chime.window] = max(levels[chime.window], min(1, age * 40) * exp(-age * 2.8))
    }
    return levels
  }

  private func followMotion(now: Double, frameTime: Float) {
    guard let reading = motion.deviceMotion else { return }

    let gravity = SIMD2(Float(reading.gravity.x), Float(reading.gravity.z))
    var resting = restingGravity ?? gravity
    resting += (gravity - resting) * (1 - exp(-frameTime * 0.4))
    restingGravity = resting
    let targetTilt = (gravity - resting) * Self.tiltAmount
    tilt += (targetTilt - tilt) * (1 - exp(-frameTime * 8))

    let push = reading.userAcceleration
    let force = simd_length(SIMD3(Float(push.x), Float(push.y), Float(push.z)))
    let range = Self.shakeRange
    let strength = min(1, (force - range.lowerBound) / (range.upperBound - range.lowerBound))
    if strength > 0 {
      stir(strength)
      strongestShake = max(strongestShake, strength)
    }
    guard strongestShake > 0, now - lastShakeReport >= Self.shakeReportInterval else { return }
    onShake?(strongestShake)
    strongestShake = 0
    lastShakeReport = now
  }
}
