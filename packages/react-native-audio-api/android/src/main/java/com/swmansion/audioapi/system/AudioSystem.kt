package com.swmansion.audioapi.system

import android.content.Context
import android.media.AudioManager
import android.os.Handler
import android.os.Looper
import com.facebook.react.bridge.ReactApplicationContext
import com.swmansion.audioapi.AudioAPIModule
import com.swmansion.audioapi.system.notification.AudioNotifications
import com.swmansion.audioapi.system.routing.AudioRouting
import com.swmansion.audioapi.system.session.AudioSession
import java.lang.ref.WeakReference

/**
 * The process-wide owner of the library's Android system integration. Holds no behavior of its
 * own: it builds the components, keeps their system subscriptions registered for the module's
 * lifetime, and releases everything in [cleanup].
 */
object AudioSystem {
  private lateinit var audioAPIModule: WeakReference<AudioAPIModule>
  private val mainHandler = Handler(Looper.getMainLooper())

  /** Every lifetime subscription of the components; [cleanup] unregisters them all. */
  private val subscriptions = mutableListOf<SystemSubscription>()

  lateinit var permissions: AudioPermissions
    private set
  lateinit var notifications: AudioNotifications
    private set
  lateinit var session: AudioSession
    private set
  lateinit var routing: AudioRouting
    private set

  /**
   * For callers Android can start before [initialize]: the foreground service and the
   * notification receivers.
   */
  val notificationsIfReady: AudioNotifications?
    get() = if (::notifications.isInitialized) notifications else null

  fun initialize(
    audioAPIModule: WeakReference<AudioAPIModule>,
    reactContext: WeakReference<ReactApplicationContext>,
  ) {
    this.audioAPIModule = audioAPIModule
    val context = reactContext.get()!!.applicationContext
    val audioManager = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    permissions = AudioPermissions(reactContext)
    notifications = AudioNotifications(reactContext, audioAPIModule, context)
    session = AudioSession(audioManager, audioAPIModule, mainHandler, context, ::emitRouteChange)
    routing = AudioRouting(audioManager, reactContext, context, mainHandler, session, ::emitRouteChange)

    // Last: route events reach the routing and the session as soon as they are registered.
    (notifications.subscriptions + routing.subscriptions).forEach { subscription ->
      subscription.register()
      subscriptions += subscription
    }
  }

  fun cleanup() {
    if (::session.isInitialized) {
      session.release()
    }

    subscriptions.forEach(SystemSubscription::unregister)
    subscriptions.clear()

    if (::routing.isInitialized) {
      routing.release()
    }
  }

  private fun emitRouteChange(reason: String) {
    audioAPIModule.get()?.invokeHandlerWithEventNameAndEventBody(
      AudioEvent.ROUTE_CHANGE.ordinal,
      mapOf("reason" to reason),
    )
  }
}
