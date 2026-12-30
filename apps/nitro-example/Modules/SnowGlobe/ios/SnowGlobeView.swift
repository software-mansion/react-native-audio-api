internal import CoreMotion
internal import MetalKit
internal import QuartzCore
internal import UIKit
internal import simd

/// Draws the snow globe shader. Everything the app and the sensors report is eased or decayed
/// here, per frame.
final class SnowGlobeView: MTKView, MTKViewDelegate {
  /// Pixels per point: the knob for GPU load. The cost grows with its square. At 1.25 an iPhone 15
  /// has 60 frames a second, but not while it also records its screen.
  private static let renderScale: CGFloat = 1.15
  /// Seconds for the whirl to fall to a third. The snow has settled after about three of them.
  private static let settleTime: Float = 2
  /// Movement in g, without gravity, where a shake starts and where it is at full strength.
  private static let shakeRange: ClosedRange<Float> = 0.8...3
  private static let shakeReportInterval = 0.1
  /// How far the view follows the phone's tilt, in radians per g.
  private static let tiltAmount = SIMD2<Float>(0.45, 0.22)
  /// How far the bell swings, in radians: all the room it has in the belfry.
  private static let bellSwing: Float = 0.36
  /// Seconds until a bare roof is covered again.
  private static let snowfallTime: Float = 45
  private static let windowCount = 8
  private static let chimeCount = 16

  /// Hears shakes on the main thread, with a strength of 0–1.
  var onShake: ((Float) -> Void)?

  private let renderer: SnowGlobeRenderer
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

  private var camera = SnowGlobeCamera()
  private var notes = [Double](repeating: -100, count: 8)
  private var nextNote = 0
  /// Strikes the bell still has to swing up for.
  private var tolls: [Double] = []
  private var bell = SIMD2<Float>()

  private var roofShaken = -100.0
  /// How much snow lies on the church, 0–1.
  private var load: Float = 1
  private var isSliding = false
  private var avalanche = Avalanche()

  private var fireworks = Fireworks()

  private let touches = TouchObserver()

  /// Frames the GPU finished in the last whole second.
  private(set) var framesPerSecond = 0
  private var framesCounted = 0
  private var countedFrom = CACurrentMediaTime()

  /// The way the phone is usually held, which is where the view is level.
  private var restingGravity: SIMD2<Float>?
  private var tilt = SIMD2<Float>()
  private var strongestShake: Float = 0
  private var lastShakeReport = 0.0

  private var chimes = [(window: Int, time: Double)](repeating: (0, -100), count: chimeCount)
  private var nextChime = 0

  init?(covering frame: CGRect) {
    guard let renderer = SnowGlobeRenderer.shared else { return nil }
    self.renderer = renderer
    super.init(frame: frame, device: renderer.queue.device)
    colorPixelFormat = SnowGlobeRenderer.pixelFormat
    preferredFramesPerSecond = 60
    isUserInteractionEnabled = false
    // Joining a window resets contentScaleFactor to the screen's, so layoutSubviews sizes the drawable.
    autoResizeDrawable = false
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
    let scale = Self.renderScale
    drawableSize = CGSize(width: (bounds.width * scale).rounded(), height: (bounds.height * scale).rounded())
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

  func setInside(_ isInside: Bool) {
    camera.setInside(isInside)
  }

  func look(_ angle: Float) {
    camera.targetOrbit = angle
  }

  func setIndoors(_ isIndoors: Bool) {
    camera.setIndoors(isIndoors)
  }

  func turnHead(_ angle: Float) {
    camera.targetHead = angle
  }

  func sing(at time: Double) {
    notes[nextNote] = time
    nextNote = (nextNote + 1) % notes.count
  }

  func toll(at time: Double) {
    tolls.append(time)
  }

  /// Brings the snow down, and tells when its pieces reach the edge of the roof, in seconds from now.
  /// Nothing falls while there is too little, or while it is already coming down.
  func shakeRoof() -> [Double] {
    guard !isSliding, load > 0.15 else { return [] }
    roofShaken = CACurrentMediaTime()
    isSliding = true
    avalanche = Avalanche()
    return avalanche.arrivals.map(Double.init)
  }

  func touchedPart() -> VillagePart {
    guard let point = touches.location(in: self) else { return .snow }
    return camera.part(at: point, in: bounds.size)
  }

  /// A rocket that bursts at this time, at a place in the view (0–1) or where the screen was last
  /// touched.
  func launch(at time: Double, to place: CGPoint?) -> Fireworks.Firework? {
    let target = place.map { CGPoint(x: $0.x * bounds.width, y: $0.y * bounds.height) }
    guard let point = target ?? touches.location(in: self) else { return nil }
    return fireworks.launch(at: camera.skyPlace(at: point, in: bounds.size), burstTime: time)
  }

  override func didMoveToWindow() {
    super.didMoveToWindow()
    touches.observe(window)
  }

  func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

  func draw(in view: MTKView) {
    let now = CACurrentMediaTime()
    let frameTime = Float(min(now - lastFrameTime, 0.1))
    lastFrameTime = now
    followMotion(now: now, frameTime: frameTime)

    camera.move(frameTime)
    // Not inside: every tap on the sky tilts a phone held in one hand, and would swing the village.
    let lean = tilt * (1 - camera.inside)
    camera.tilt = lean
    stirred *= exp(-frameTime / Self.settleTime)
    swirl += (stirred - swirl) * (1 - exp(-frameTime * 9))
    spin += (0.07 + 3.4 * swirl) * frameTime
    // Whirling snow rises, and calm snow falls.
    fall += (0.11 - 0.85 * swirl * swirl) * frameTime
    swingBell(now: now, frameTime: frameTime)
    moveRoofSnow(now: now, frameTime: frameTime)

    speed += (targetSpeed - speed) * (1 - exp(-frameTime * 4))
    keyAngle = (keyAngle + speed * 1.5 * frameTime).truncatingRemainder(dividingBy: 2 * .pi)

    let inside = camera.inside
    // Inside, the village stands still at 0, where the app's sounds have their places.
    turn = remainder(turn + speed * 0.22 * (1 - inside) * frameTime, 2 * .pi)
    if camera.isInside { turn *= exp(-frameTime * 2.5) }

    guard let descriptor = currentRenderPassDescriptor,
      let drawable = currentDrawable,
      let buffer = renderer.queue.makeCommandBuffer(),
      let encoder = buffer.makeRenderCommandEncoder(descriptor: descriptor)
    else { return }

    let windows = windowLevels(at: now)
    let noteAges = notes.map { Float(now - $0) }.filter { $0 >= 0 }.sorted().prefix(4) + [100, 100, 100, 100]
    let singing = min(1, noteAges[0] * 12) * exp(-noteAges[0] * 2.6)
    let yaw = camera.yaw
    var uniforms = [
      SIMD4(Float(drawableSize.width), Float(drawableSize.height), Float(now - startTime), swirl),
      SIMD4(lean.x, lean.y, keyAngle, turn),
      SIMD4(spin, fall, windows.max() ?? 0, inside),
      SIMD4(windows[0], windows[1], windows[2], windows[3]),
      SIMD4(windows[4], windows[5], windows[6], windows[7]),
      SIMD4(camera.orbit, camera.door, bell.x, singing),
      SIMD4(noteAges[0], noteAges[1], noteAges[2], noteAges[3]),
      SIMD4(camera.eye, camera.lift),
      SIMD4(cos(yaw), sin(yaw), Float(min(now - roofShaken, 100)), camera.isInHouse ? 1 : 0),
      SIMD4(camera.vista, load, isSliding ? 1 : 0, 0),
    ]

    uniforms += avalanche.pieces + fireworks.uniforms(at: now)

    encoder.setRenderPipelineState(renderer.pipeline)
    encoder.setFragmentTextures(renderer.village.textures, range: 0..<renderer.village.textures.count)
    encoder.setFragmentBytes(
      &uniforms, length: MemoryLayout<SIMD4<Float>>.stride * uniforms.count, index: 0)
    encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
    encoder.endEncoding()
    // Metal calls this on a thread of its own.
    buffer.addCompletedHandler { [weak self] buffer in
      let time = buffer.gpuEndTime
      DispatchQueue.main.async { self?.countFrame(finishedAt: time) }
    }
    if presentsWithTransaction {
      buffer.commit()
      buffer.waitUntilScheduled()
      drawable.present()
    } else {
      buffer.present(drawable)
      buffer.commit()
    }
  }

  /// By the GPU's own clock: a busy main thread hears of its frames late, and several at once.
  private func countFrame(finishedAt time: Double) {
    framesCounted += 1
    guard time - countedFrom >= 1 else { return }
    framesPerSecond = Int((Double(framesCounted) / (time - countedFrom)).rounded())
    framesCounted = 0
    countedFrom = time
  }

  /// A pendulum that gets a push early enough to be at its highest when the bell strikes.
  private func swingBell(now: Double, frameTime: Float) {
    let rate: Float = 7
    let quarter = Double(Float.pi / 2 / rate)
    if tolls.contains(where: { $0 - quarter <= now }) {
      tolls.removeAll { $0 - quarter <= now }
      // Up to a full swing, whatever it did before: pushes that add up take it through the tower.
      let left = max(0, Self.bellSwing * Self.bellSwing - bell.x * bell.x)
      bell.y = (bell.y < 0 ? -1 : 1) * rate * left.squareRoot()
    }
    bell.y -= (rate * rate * bell.x + 0.55 * bell.y) * frameTime
    bell.x += bell.y * frameTime
  }

  /// Once the last piece is down, the snow slowly comes back: sooner when more of it is in the air.
  private func moveRoofSnow(now: Double, frameTime: Float) {
    if !isSliding {
      load = min(1, load + frameTime / Self.snowfallTime * (1 + 3 * swirl))
    } else if Float(now - roofShaken) > avalanche.duration {
      isSliding = false
      load = 0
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
