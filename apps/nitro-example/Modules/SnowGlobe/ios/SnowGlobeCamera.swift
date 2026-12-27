internal import CoreGraphics
internal import Foundation
internal import simd

/// Where the picture is taken from: outside, in the village, or in the red house. Places are the
/// shader's, with the village at rest. The times match those in MusicBox.ts.
struct SnowGlobeCamera {
  private static let enterTime: Float = 3.4
  private static let leaveTime: Float = 3.2
  /// Before it leaves, the camera steps back in to where the glass is around it.
  private static let returnTime: Float = 0.45
  // The way into the house: the door opens, then the camera walks.
  private static let doorTime: Float = 0.9
  private static let walkDelay: Float = 0.5
  private static let walkTime: Float = 3
  private static let walkBackTime: Float = 2.6

  /// How far from the tree the camera walks around the village, and how much further back it steps
  /// for the church, which is tall and stands close. `ringDistance` in village.ts is the same.
  private static let walkRadius: Float = 0.94
  private static let churchStep: Float = 0.26
  private static let churchAngle: Float = -0.10
  private static let churchWidth: Float = 0.5

  /// `insideHeight` in the shader.
  private static let height: Float = -0.30
  /// How steeply up a touch is in the sky: over the roofs.
  private static let skyline: Float = 0.22
  /// The slope of the lens inside, in the shader too.
  private static let slope: Float = 0.56
  private static let lookUp: Float = 0.20

  /// `buildings` and `buildingTurns` in the shader.
  private static let house = SIMD3<Float>(0.52, -0.46, -0.06)
  private static let houseTurn = SIMD2<Float>(0.88, 0.475)
  /// The way the camera faces when it looks at the fireplace.
  private static let houseYaw: Float = -0.495

  private(set) var isInside = false
  /// 0 is outside, 1 is in the village.
  private(set) var inside: Float = 0
  private var insideFrom: Float = 0
  private var flightClock: Float = 100

  private var isIndoors = false
  /// The way from the village (0) to the middle of the room (1).
  private var walk: Float = 0
  private var walkFrom: Float = 0
  private var walkClock: Float = 100
  private(set) var door: Float = 0

  var targetOrbit: Float = 0
  private(set) var orbit: Float = 0
  /// The camera's distance from the tree.
  private var stand: Float = walkRadius
  /// How far the snow goes on beyond the glass, 0–1: the camera steps back past where it was.
  private(set) var vista: Float = 0
  /// The phone's tilt: to the side and up.
  var tilt = SIMD2<Float>()
  var targetHead: Float = 0
  private var head: Float = 0

  mutating func setInside(_ isInside: Bool) {
    guard isInside != self.isInside else { return }
    self.isInside = isInside
    insideFrom = inside
    flightClock = isInside ? 0 : -Self.returnTime
    guard !isInside else { return }
    isIndoors = false
    walk = 0
    door = 0
  }

  mutating func setIndoors(_ isIndoors: Bool) {
    guard isIndoors != self.isIndoors, isInside || !isIndoors else { return }
    self.isIndoors = isIndoors
    walkFrom = walk
    walkClock = 0
  }

  mutating func move(_ time: Float) {
    flightClock += time
    inside =
      isInside
      ? insideFrom + (1 - insideFrom) * Self.ease(flightClock / Self.enterTime)
      : insideFrom * (1 - Self.ease(flightClock / Self.leaveTime))
    let isThere = isInside && inside == 1
    orbit += (targetOrbit - orbit) * (1 - exp(-time * (isThere ? 10 : 2)))
    let follow = 1 - exp(-time * (isThere ? 2 : 10))
    stand += ((isThere ? Self.distance(at: orbit) : Self.walkRadius) - stand) * follow
    vista += ((isThere ? 1 : 0) - vista) * follow

    walkClock += time
    let doorStep = time / Self.doorTime
    if isIndoors {
      door = min(1, door + doorStep)
      walk = walkFrom + (1 - walkFrom) * Self.ease((walkClock - Self.walkDelay) / Self.walkTime)
    } else {
      walk = walkFrom * (1 - Self.ease(walkClock / Self.walkBackTime))
      if walk < 0.35 { door = max(0, door - doorStep) }
    }
    head += ((isIndoors ? targetHead : 0) - head) * (1 - exp(-time * (isIndoors ? 10 : 3)))
  }

  private var ringEye: SIMD3<Float> {
    SIMD3(-stand * sin(orbit + tilt.x), Self.height, stand * cos(orbit + tilt.x))
  }

  private static func distance(at angle: Float) -> Float {
    let away = remainder(angle - churchAngle, 2 * .pi) / churchWidth
    return walkRadius + churchStep * exp(-away * away)
  }

  /// In a curve over the snow, down to the height of a person, and straight through the door.
  var eye: SIMD3<Float> {
    guard walk > 0 else { return ringEye }
    let points = [Self.toHouse(ringEye), SIMD3(0.02, 0.11, 0.42), SIMD3(0, 0.058, 0.30), SIMD3(0, 0.055, 0.095)]
    let back = 1 - walk
    let place =
      points[0] * back * back * back + points[1] * 3 * back * back * walk
      + points[2] * 3 * back * walk * walk + points[3] * walk * walk * walk
    return Self.fromHouse(place)
  }

  var yaw: Float {
    let away = remainder(Self.houseYaw - orbit, 2 * .pi)
    return orbit + away * Self.ease(walk * 1.5) + head + tilt.x
  }

  /// How far up it looks.
  var lift: Float { Self.lookUp * (1 - Self.ease(walk * 1.3)) + tilt.y }

  /// The rooms' walls are thin: past the door's frame, only the room is left to draw.
  var isInHouse: Bool {
    guard walk > 0 else { return false }
    let place = Self.toHouse(eye)
    return place.z < 0.1565 && abs(place.x) < 0.13
  }

  /// What is seen at a point of the view.
  func part(at point: CGPoint, in size: CGSize) -> VillagePart {
    guard isInside, inside == 1, walk == 0 else { return .snow }
    let ray = Self.ray(through: Self.viewPoint(point, in: size), yaw: yaw, lift: lift)
    let eye = self.eye

    /// How far away a ball is, if the ray meets it.
    func hit(_ center: SIMD3<Float>, _ radius: Float) -> Float? {
      let to = center - eye
      let along = simd_dot(to, ray)
      return along > 0 && simd_length(to - ray * along) < radius ? along : nil
    }
    var found: [(part: VillagePart, distance: Float)] = []
    func add(_ part: VillagePart, _ distance: Float?) {
      if let distance { found.append((part, distance)) }
    }
    // Only from the front is it a door.
    if Self.toHouse(eye).z > 0.18 {
      add(.door, hit(Self.fromHouse(SIMD3(0, 0.045, 0.156)), 0.055))
    }
    add(.church, hit(SIMD3(0.0625, -0.10, 0.6245), 0.10))
    add(.church, hit(SIMD3(0.0625, -0.26, 0.6245), 0.09))
    return found.min { $0.distance < $1.distance }?.part ?? (ray.y > Self.skyline ? .sky : .snow)
  }

  /// Where in the sky a rocket bursts that is aimed at a point of the view.
  func skyPlace(at point: CGPoint, in size: CGSize) -> SIMD3<Float> {
    let ray = Self.ray(through: Self.viewPoint(point, in: size), yaw: yaw, lift: lift)
    return eye + ray * Float.random(in: 3.0...3.6)
  }

  /// The view's own coordinates: 0 in the middle, y up.
  private static func viewPoint(_ point: CGPoint, in size: CGSize) -> SIMD2<Float> {
    let unit = min(size.width * 0.5, size.height * 0.27)
    return SIMD2(Float((point.x - size.width / 2) / unit), Float((size.height / 2 - point.y) / unit))
  }

  private static func ray(through point: SIMD2<Float>, yaw: Float, lift: Float) -> SIMD3<Float> {
    simd_normalize(
      SIMD3(cos(yaw), 0, sin(yaw)) * point.x * slope + SIMD3(0, point.y * slope + lift, 0)
        + SIMD3(sin(yaw), 0, -cos(yaw)))
  }

  private static func toHouse(_ p: SIMD3<Float>) -> SIMD3<Float> {
    let q = p - house
    return SIMD3(q.x * houseTurn.x - q.z * houseTurn.y, q.y, q.x * houseTurn.y + q.z * houseTurn.x)
  }

  private static func fromHouse(_ q: SIMD3<Float>) -> SIMD3<Float> {
    house + SIMD3(q.x * houseTurn.x + q.z * houseTurn.y, q.y, -q.x * houseTurn.y + q.z * houseTurn.x)
  }

  private static func ease(_ x: Float) -> Float {
    let x = min(1, max(0, x))
    return x * x * (3 - 2 * x)
  }
}
