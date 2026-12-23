internal import MetalKit
internal import NitroModules
internal import QuartzCore
internal import UIKit

final class HybridSnowGlobe: HybridSnowGlobeSpec {
  private var view: SnowGlobeView?
  private var onShake: (any Callback<(Double), Void>)?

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

  func setSpeed(speed: Double) throws {
    onMain { self.view?.setSpeed(Float(speed)) }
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
