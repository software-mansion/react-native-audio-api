internal import NitroModules
internal import UIKit

final class HybridShaderBackdrop: HybridShaderBackdropSpec {
  private var view: BackdropView?

  func attach() throws {
    onMain {
      guard let window = Self.appWindow else { return }
      // The root view and every screen cover the window, so they have to let the backdrop through.
      window.rootViewController.map(Self.clearBackgrounds)
      guard self.view == nil, let view = BackdropView(covering: window.bounds) else { return }
      view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      window.insertSubview(view, at: 0)
      self.view = view
    }
  }

  func detach() throws {
    onMain {
      self.view?.removeFromSuperview()
      self.view = nil
    }
  }

  func pulse(strength: Double) throws {
    onMain { self.view?.pulse(Float(strength)) }
  }

  func ripple(x: Double, y: Double, strength: Double) throws {
    onMain { self.view?.ripple(x: Float(x), y: Float(y), strength: Float(strength)) }
  }

  func setMood(energy: Double, hue: Double, gloom: Double) throws {
    onMain { self.view?.setMood(energy: Float(energy), hue: Float(hue), gloom: Float(gloom)) }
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
