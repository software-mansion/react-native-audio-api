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
import java.lang.ref.WeakReference

/**
 * The process-wide owner of the library's Android system integration. Holds no behavior of its
 * own: it builds the components, keeps their system subscriptions registered for the module's
 * lifetime, and releases everything in [cleanup].
 */
object AudioSystem {
  private val mainHandler = Handler(Looper.getMainLooper())

  /** Shared by the session and routing; see [CommunicationRoute]. */
  private lateinit var communicationRoute: CommunicationRoute

  /** Every lifetime subscription of the components; [cleanup] unregisters them all. */
  private val subscriptions = mutableListOf<SystemSubscription>()

  lateinit var notifications: AudioNotifications
    private set
  lateinit var session: AudioSession
    private set
  lateinit var routing: AudioRouting
    private set

  /**
   * For callers Android can start before [initialize]: the foreground service and the
   * notification receivers. Null again after [cleanup].
   */
  var notificationsIfReady: AudioNotifications? = null
    private set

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
    communicationRoute = CommunicationRoute(audioManager)
    notifications = AudioNotifications(applicationContext, emitter, artworkLoader)
    notificationsIfReady = notifications
    session = AudioSession(audioManager, emitter, mainHandler, applicationContext, communicationRoute)
    routing = AudioRouting(audioManager, applicationContext, emitter, communicationRoute)
    val routeEvents =
      AudioRouteEvents(
        audioManager,
        applicationContext,
        mainHandler,
        RouteEventDispatch(routing, session),
      )

    // Last: route events reach the routing and the session as soon as they are registered.
    buildList {
      addAll(this@AudioSystem.notifications.subscriptions)
      addAll(this@AudioSystem.session.subscriptions)
      add(routeEvents)
    }.forEach { subscription ->
      subscription.register()
      subscriptions += subscription
    }
  }

  fun cleanup() {
    notificationsIfReady = null
    if (::notifications.isInitialized) {
      notifications.release()
    }
    if (::session.isInitialized) {
      session.release()
    }

    subscriptions.forEach(SystemSubscription::unregister)
    subscriptions.clear()

    if (::routing.isInitialized) {
      routing.release()
    }

    // Last: the recording's teardown above can hand the route back to a session request that the
    // session's own release, posted to the main thread, has not withdrawn yet.
    if (::communicationRoute.isInitialized && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      communicationRoute.release()
    }
  }
}
