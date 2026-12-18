package com.swmansion.audioapi.system

import android.content.Context
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import com.swmansion.audioapi.AudioAPIModule
import com.swmansion.audioapi.system.notification.ArtworkLoader
import com.swmansion.audioapi.system.notification.AudioNotifications
import com.swmansion.audioapi.system.routing.AudioRouteEvents
import com.swmansion.audioapi.system.routing.AudioRouting
import com.swmansion.audioapi.system.session.AudioSession
import com.swmansion.audioapi.system.session.RecordingSilenceListener
import java.lang.ref.WeakReference

/**
 * The process-wide owner of the library's Android system integration. Holds no behavior of its
 * own: it builds the components, keeps their system subscriptions registered for the module's
 * lifetime, and releases everything in [cleanup].
 */
object AudioSystem {
  private val mainHandler = Handler(Looper.getMainLooper())

  /** Everything [initialize] builds, published in one write and released together. */
  private class Components(
    val notifications: AudioNotifications,
    val session: AudioSession,
    val routing: AudioRouting,
    val recordingSilence: RecordingSilenceListener,
    /** Shared by the session and routing; see [CommunicationRoute]. */
    val communicationRoute: CommunicationRoute,
    /** Every lifetime subscription of the components; [cleanup] unregisters them all. */
    val subscriptions: List<SystemSubscription>,
  )

  /**
   * Null before [initialize] and again after [cleanup]. Android can start the foreground service
   * and the notification receivers outside that window, so every caller handles null. Any thread.
   */
  @Volatile
  private var components: Components? = null

  val notifications: AudioNotifications? get() = components?.notifications
  val session: AudioSession? get() = components?.session
  val routing: AudioRouting? get() = components?.routing
  val recordingSilence: RecordingSilenceListener? get() = components?.recordingSilence

  /**
   * [applicationContext] is held for the process's lifetime. [artworkLoader] comes from the host
   * because it loads through React Native's image pipeline; nothing else here needs React Native.
   */
  fun initialize(
    audioAPIModule: WeakReference<AudioAPIModule>,
    applicationContext: Context,
    artworkLoader: ArtworkLoader,
  ) {
    val emitter = AudioEventEmitter(audioAPIModule)
    val audioManager = applicationContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    NativeFileInfo.initialize(applicationContext)
    val communicationRoute = CommunicationRoute(audioManager)
    val notifications = AudioNotifications(applicationContext, emitter, artworkLoader)
    val session = AudioSession(audioManager, emitter, mainHandler, applicationContext, communicationRoute)
    val routing = AudioRouting(audioManager, applicationContext, emitter, communicationRoute)
    val routeEvents = AudioRouteEvents(audioManager, applicationContext, mainHandler, RouteEventDispatch(routing, session))
    val recordingSilence = RecordingSilenceListener(audioManager, emitter, mainHandler)
    val subscriptions = notifications.subscriptions + recordingSilence + routeEvents

    components = Components(notifications, session, routing, recordingSilence, communicationRoute, subscriptions)
    // Last: route events reach the routing and the session as soon as they are registered.
    subscriptions.forEach(SystemSubscription::register)
  }

  fun cleanup() {
    val released = components ?: return
    // First: late callers find nothing rather than a component being released.
    components = null

    released.notifications.release()
    released.session.release()
    released.subscriptions.forEach(SystemSubscription::unregister)
    released.routing.release()

    // Last: the recording's teardown above can hand the route back to a session request that the
    // session's own release, posted to the main thread, has not withdrawn yet.
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      released.communicationRoute.release()
    }
  }
}
