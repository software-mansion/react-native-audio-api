import NitroUIRuntime
import UIKit

final class SceneDelegate: NitroUISceneDelegate {
  override func scene(
    _ scene: UIScene,
    willConnectTo session: UISceneSession,
    options connectionOptions: UIScene.ConnectionOptions
  ) {
    super.scene(scene, willConnectTo: session, options: connectionOptions)
    // Keeps the launch screen's colour until the first frame, instead of a white flash.
    window?.rootViewController?.view.backgroundColor = UIColor(named: "LaunchBackground")
  }
}
