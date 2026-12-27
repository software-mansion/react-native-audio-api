internal import simd

/// How the church's snow comes down this time: in pieces, on both sides of the roof at once, and in
/// no order that could be seen, except that a piece can't pass the one below it.
struct Avalanche {
  private static let rowCount = 3
  private static let columnCount = 5
  /// A piece creeps this long before it slides, and has left the roof after this way. Both are the
  /// shader's.
  private static let creepTime: Float = 0.55
  private static let roofLength: Float = 0.176

  /// For the shader: when a piece lets go, and how fast it gets, on the left side of the roof and on
  /// the right. Rows from the eaves up, each from the back of the church to the front.
  let pieces: [SIMD4<Float>]

  init() {
    func side() -> [[SIMD2<Float>]] {
      var row = Self.scattered().enumerated().map { place, turn in
        SIMD2(0.1 + 0.42 * Float(turn) + .random(in: 0...0.3), Float.random(in: 0.06...0.13))
      }
      return (0..<Self.rowCount).map { index in
        if index > 0 {
          row = row.map { SIMD2($0.x + .random(in: 0.12...0.75), $0.y * .random(in: 0.8...1.05)) }
        }
        return row
      }
    }
    pieces = zip(side(), side()).flatMap { left, right in
      zip(left, right).map { SIMD4(lowHalf: $0, highHalf: $1) }
    }
  }

  /// Whose turn it is, from the back to the front: never one after the other along the roof.
  private static func scattered() -> [Int] {
    while true {
      let turns = Array(0..<columnCount).shuffled()
      let steps = zip(turns, turns.dropFirst()).map { $1 - $0 }
      if zip(steps, steps.dropFirst()).allSatisfy({ $0.signum() != $1.signum() }) { return turns }
    }
  }

  private var sides: [SIMD2<Float>] { pieces.flatMap { [$0.lowHalf, $0.highHalf] } }

  /// Until the roof is bare.
  var duration: Float {
    sides.map { $0.x + Self.creepTime + (Self.roofLength / $0.y).squareRoot() }.max()! + 0.1
  }

  /// When the snow pours over the edge, at the places along both sides.
  var arrivals: [Float] {
    let middleRow = pieces[Self.columnCount..<(2 * Self.columnCount)]
    return middleRow.flatMap { [$0.lowHalf, $0.highHalf] }
      .map { $0.x + Self.creepTime + (Self.roofLength / 2 / $0.y).squareRoot() }
      .sorted()
  }
}
