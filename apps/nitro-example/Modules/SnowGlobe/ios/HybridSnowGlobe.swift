internal import MetalKit
internal import NitroModules
internal import QuartzCore
internal import UIKit

final class HybridSnowGlobe: HybridSnowGlobeSpec {
  private var view: SnowGlobeView?
  private var onShake: (any Callback<(Double), Void>)?

  override init() throws {
    try super.init()
    DispatchQueue.global(qos: .userInitiated).async { _ = SnowGlobeRenderer.shared }
  }

  func attach() throws {
    onMain {
      guard let window = Self.appWindow else { return }
      // The root view and every screen cover the window, so they have to let the globe through.
      window.rootViewController.map(Self.clearBackgrounds)
      guard self.view == nil, let view = SnowGlobeView(covering: window.bounds) else { return }
      view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      view.onShake = { [weak self = self] strength in self?.onShake?.callAndForget(Double(strength)) }
      // Behind the app, but in front of another shader that is already there.
      window.insertSubview(view, at: window.subviews.firstIndex { !($0 is MTKView) } ?? 0)
      self.view = view
    }
  }

  func detach() throws {
    onMain {
      self.view?.removeFromSuperview()
      self.view = nil
    }
  }

  func stir(strength: Double) throws {
    onMain { self.view?.stir(Float(strength)) }
  }

  func chime(pitch: Double, delay: Double) throws {
    let time = CACurrentMediaTime() + delay
    onMain { self.view?.chime(pitch: Float(pitch), at: time) }
  }

  func sing(delay: Double) throws {
    let time = CACurrentMediaTime() + delay
    onMain { self.view?.sing(at: time) }
  }

  func toll(delay: Double) throws {
    let time = CACurrentMediaTime() + delay
    onMain { self.view?.toll(at: time) }
  }

  func setSpeed(speed: Double) throws {
    onMain { self.view?.setSpeed(Float(speed)) }
  }

  func setInside(isInside: Bool) throws {
    onMain { self.view?.setInside(isInside) }
  }

  func look(angle: Double) throws {
    onMain { self.view?.look(Float(angle)) }
  }

  func setIndoors(isIndoors: Bool) throws {
    onMain { self.view?.setIndoors(isIndoors) }
  }

  func turnHead(angle: Double) throws {
    onMain { self.view?.turnHead(Float(angle)) }
  }

  func shakeRoof() throws -> [Double] {
    if Thread.isMainThread { return view?.shakeRoof() ?? [] }
    return DispatchQueue.main.sync { self.view?.shakeRoof() ?? [] }
  }

  func launch(delay: Double, place: SkyPlace?) throws -> Burst {
    let time = CACurrentMediaTime() + delay
    let target = place.map { CGPoint(x: $0.x, y: $0.y) }
    let launch = { () -> Burst in
      guard let firework = self.view?.launch(at: time, to: target) else {
        return Burst(x: 0, y: 1, z: 0)
      }
      let place = firework.place
      return Burst(x: Double(place.x), y: Double(place.y), z: Double(place.z))
    }
    return Thread.isMainThread ? launch() : DispatchQueue.main.sync(execute: launch)
  }

  func framesPerSecond() throws -> Double {
    if Thread.isMainThread { return Double(view?.framesPerSecond ?? 0) }
    return DispatchQueue.main.sync { Double(self.view?.framesPerSecond ?? 0) }
  }

  func touchedPart() throws -> VillagePart {
    if Thread.isMainThread { return view?.touchedPart() ?? .snow }
    return DispatchQueue.main.sync { self.view?.touchedPart() ?? .snow }
  }

  func setOnShake(listener: (any Callback<(Double), Void>)?) throws {
    onMain { self.onShake = listener }
  }

  private static func clearBackgrounds(_ controller: UIViewController) {
    controller.view.backgroundColor = .clear
    controller.children.forEach(clearBackgrounds)
  }

  private static var appWindow: UIWindow? {
    let windows = UIApplication.shared.connectedScenes
      .compactMap { $0 as? UIWindowScene }
      .flatMap(\.windows)
    return windows.first(where: \.isKeyWindow) ?? windows.first
  }

  private func onMain(_ work: @escaping () -> Void) {
    if Thread.isMainThread {
      work()
    } else {
      DispatchQueue.main.async(execute: work)
    }
  }
}
