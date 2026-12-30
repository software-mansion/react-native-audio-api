internal import simd

/// The rockets in the sky, and the light they throw on everything.
struct Fireworks {
  /// As many as the shader has room for: a new one takes the place of the oldest.
  private static let count = 12
  /// Seconds for the light of a burst to fall to a third.
  private static let flashTime: Float = 0.35
  private static let colors: [SIMD3<Float>] = [
    SIMD3(1.0, 0.18, 0.12), SIMD3(0.22, 0.52, 1.0), SIMD3(0.25, 1.0, 0.42), SIMD3(1.0, 0.62, 0.22),
    SIMD3(0.78, 0.32, 1.0), SIMD3(1.0, 0.32, 0.62), SIMD3(0.30, 0.95, 0.95),
  ]

  struct Firework {
    var place = SIMD3<Float>()
    var color = SIMD3<Float>()
    var reach: Float = 0
    var burstTime = -100.0
    var seed: Float = 0
    var isWillow = false
  }

  private var fireworks = [Firework](repeating: Firework(), count: count)
  private var next = 0
  private var lastColor = 0

  /// A rocket that bursts at this time and place. No two in a row have the same color.
  mutating func launch(at place: SIMD3<Float>, burstTime: Double) -> Firework {
    lastColor = (lastColor + .random(in: 1..<Self.colors.count)) % Self.colors.count
    let firework = Firework(
      place: place, color: Self.colors[lastColor], reach: .random(in: 0.7...1.0),
      burstTime: burstTime, seed: .random(in: 0..<1), isWillow: .random(in: 0..<1) < 0.3)
    fireworks[next] = firework
    next = (next + 1) % Self.count
    return firework
  }

  /// `flash`, `flashFrom` and `fireworks` of the shader's uniforms.
  func uniforms(at now: Double) -> [SIMD4<Float>] {
    var light = SIMD3<Float>()
    var from = SIMD3<Float>(0, 0.001, 0)
    var rows: [SIMD4<Float>] = []
    for firework in fireworks {
      let age = Float(now - firework.burstTime)
      if age >= 0 {
        let level = exp(-age / Self.flashTime)
        light += (firework.isWillow ? Self.colors[3] : firework.color) * level * 0.9
        from += simd_normalize(firework.place) * level
      }
      rows.append(SIMD4(firework.place, 0))
      rows.append(SIMD4(firework.color, 0))
      rows.append(SIMD4(firework.reach, age, firework.seed, firework.isWillow ? 1 : 0))
    }
    return [SIMD4(light, 0), SIMD4(simd_normalize(from), 0)] + rows
  }
}
