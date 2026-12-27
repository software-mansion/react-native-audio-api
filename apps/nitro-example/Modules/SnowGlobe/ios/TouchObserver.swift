internal import UIKit

/// Remembers where the window was last touched, without taking part in any gesture.
final class TouchObserver: NSObject, UIGestureRecognizerDelegate {
  private let recognizer = UITapGestureRecognizer()
  private var lastPoint: CGPoint?

  override init() {
    super.init()
    recognizer.delegate = self
  }

  func observe(_ window: UIWindow?) {
    recognizer.view?.removeGestureRecognizer(recognizer)
    window?.addGestureRecognizer(recognizer)
  }

  func location(in view: UIView) -> CGPoint? {
    lastPoint.map { view.convert($0, from: nil) }
  }

  func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldReceive touch: UITouch) -> Bool {
    lastPoint = touch.location(in: nil)
    return false
  }
}
