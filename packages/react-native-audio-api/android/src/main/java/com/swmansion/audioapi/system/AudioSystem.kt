package com.swmansion.audioapi.system

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.content.Context
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.annotation.RequiresApi
import androidx.annotation.RequiresPermission
import androidx.core.app.ActivityCompat
import androidx.core.app.NotificationCompat
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.bridge.ReadableMap
import com.facebook.react.bridge.WritableArray
import com.facebook.react.bridge.WritableMap
import com.facebook.react.modules.core.PermissionAwareActivity
import com.facebook.react.modules.core.PermissionListener
import com.swmansion.audioapi.AudioAPIModule
import com.swmansion.audioapi.system.PermissionRequestListener.Companion.RECORDING_REQUEST_CODE
import com.swmansion.audioapi.system.notification.NotificationRegistry
import com.swmansion.audioapi.system.notification.PlaybackNotification
import com.swmansion.audioapi.system.notification.PlaybackNotificationReceiver
import com.swmansion.audioapi.system.notification.RecordingNotification
import com.swmansion.audioapi.system.routing.AudioInputRouter
import com.swmansion.audioapi.system.routing.AudioRouteEvents
import com.swmansion.audioapi.system.routing.BluetoothScoLink
import com.swmansion.audioapi.system.routing.RouteChangeReason
import com.swmansion.audioapi.system.session.AudioFocusListener
import com.swmansion.audioapi.system.session.CommunicationSession
import com.swmansion.audioapi.system.session.VolumeChangeListener
import java.lang.ref.WeakReference

object AudioSystem {
  const val CHANNEL_ID = "react-native-audio-api"

  private lateinit var audioAPIModule: WeakReference<AudioAPIModule>
  private lateinit var reactContext: WeakReference<ReactApplicationContext>
  private lateinit var audioManager: AudioManager
  private val mainHandler = Handler(Looper.getMainLooper())

  /** Every system subscription the module holds; [cleanup] unregisters them all. */
  private val subscriptions = mutableListOf<SystemSubscription>()

  private lateinit var notificationRegistry: NotificationRegistry

  private lateinit var audioFocusListener: AudioFocusListener
  private lateinit var communicationSession: CommunicationSession

  /** Registered only while JS observes volume, see [observeVolumeChanges]. */
  private lateinit var volumeChanges: SystemSubscription

  lateinit var inputRouter: AudioInputRouter
    private set

  fun initialize(
    audioAPIModule: WeakReference<AudioAPIModule>,
    reactContext: WeakReference<ReactApplicationContext>,
  ) {
    this.audioAPIModule = audioAPIModule
    this.reactContext = reactContext
    this.audioManager = reactContext.get()?.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    val applicationContext = reactContext.get()!!.applicationContext

    initializeNotifications(applicationContext)
    initializeAudioSession(applicationContext)
    // Last: route events reach the input router and the communication session once registered.
    initializeRouting(applicationContext)
  }

  /** The foreground service, the notification channel and registry, and the playback controls. */
  private fun initializeNotifications(context: Context) {
    ForegroundServiceManager.initialize(reactContext)
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      createChannel()
    }
    notificationRegistry = NotificationRegistry(reactContext, audioAPIModule)

    PlaybackNotificationReceiver.setAudioAPIModule(audioAPIModule.get())
    val playbackFilter =
      IntentFilter(PlaybackNotification.MEDIA_BUTTON).apply {
        addAction(PlaybackNotificationReceiver.ACTION_NOTIFICATION_DISMISSED)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_FORWARD)
        addAction(PlaybackNotificationReceiver.ACTION_SKIP_BACKWARD)
      }
    subscribe(BroadcastSubscription(context, PlaybackNotificationReceiver(), playbackFilter, exported = false))
  }

  /** Audio focus, the communication session, and the volume events JS can observe. */
  private fun initializeAudioSession(context: Context) {
    audioFocusListener =
      AudioFocusListener(WeakReference(audioManager), audioAPIModule, mainHandler) {
        communicationSession.isActive
      }
    communicationSession = CommunicationSession(audioManager, audioFocusListener, ::emitRouteChange)

    val volumeChangeListener = VolumeChangeListener(audioAPIModule, ::getSystemVolume)
    volumeChanges =
      BroadcastSubscription(context, volumeChangeListener, volumeChangeListener.getIntentFilter(), exported = false)
    subscriptions += volumeChanges
  }

  /** The input router and the route events that drive it. */
  private fun initializeRouting(context: Context) {
    inputRouter = AudioInputRouter(audioManager, BluetoothScoLink(audioManager, reactContext), ::dispatchRouteChange)
    subscribe(AudioRouteEvents(audioManager, context, mainHandler, RouteEventDispatch))
  }

  private fun subscribe(subscription: SystemSubscription) {
    subscription.register()
    subscriptions += subscription
  }

  fun dispatchRouteChange(reason: RouteChangeReason) = emitRouteChange(reason.eventName)

  /** Hands each system route event to the components that act on it, on the main thread. */
  private object RouteEventDispatch : AudioRouteEvents.Listener {
    override fun onDevicesAdded(devices: Array<out AudioDeviceInfo>) {
      inputRouter.followAddedInputDevices(devices)
      dispatchRouteChange(RouteChangeReason.NEW_DEVICE_AVAILABLE)
    }

    override fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>) {
      inputRouter.forgetPreferredInputDeviceIfRemoved(devices)
      dispatchRouteChange(RouteChangeReason.OLD_DEVICE_UNAVAILABLE)
    }

    override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
      inputRouter.onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
      communicationSession.onCommunicationDeviceChanged()
    }

    override fun onScoAudioStateChanged(connected: Boolean) {
      // Android 12+ follows the communication device instead, which changes with the link.
      if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
        inputRouter.onCommunicationRouteChanged(scoRouted = connected)
      }
    }
  }

  /** The system output volume on the volumeChange event's own scale:
   * STREAM_MUSIC volume as a 0..1 fraction of its maximum. */
  fun getSystemVolume(): Double {
    val current = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC).toDouble()
    val max = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).toDouble()
    return if (max > 0) current / max else 0.0
  }

  fun getDevicePreferredSampleRate(): Double = this.audioManager.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE).toDouble()

  fun setSystemOptions(
    androidMode: String?,
    androidCommunicationDevice: String?,
  ) {
    runOnMain {
      communicationSession.configure(androidMode, androidCommunicationDevice)
    }
  }

  fun setAudioSessionActivity(
    enabled: Boolean,
    onComplete: (String?) -> Unit,
  ) {
    runOnMain {
      if (enabled) {
        onComplete(communicationSession.activate())
      } else {
        communicationSession.deactivate()
        onComplete(null)
      }
    }
  }

  fun observeAudioInterruptions(
    focus: Int,
    enabled: Boolean,
  ) {
    runOnMain {
      if (communicationSession.isActive) {
        return@runOnMain
      }
      if (enabled) {
        audioFocusListener.requestAudioFocus(focus)
      } else {
        audioFocusListener.abandonAudioFocus()
      }
    }
  }

  fun setCommunicationDevice(
    device: String,
    onComplete: (String?) -> Unit,
  ) {
    runOnMain {
      onComplete(communicationSession.requestDevice(device))
    }
  }

  @RequiresApi(Build.VERSION_CODES.O)
  fun getCommunicationDevice(onComplete: (ReadableMap?) -> Unit) {
    runOnMain {
      onComplete(communicationSession.currentDevice()?.let(::describeDevice))
    }
  }

  fun cleanup() {
    runOnMain {
      if (::communicationSession.isInitialized) {
        communicationSession.deactivate()
      }

      if (::audioFocusListener.isInitialized) {
        audioFocusListener.abandonAudioFocus()
      }
    }

    subscriptions.forEach(SystemSubscription::unregister)
    subscriptions.clear()

    if (::inputRouter.isInitialized) {
      inputRouter.cleanup()
    }
  }

  private fun emitRouteChange(reason: String) {
    audioAPIModule.get()?.invokeHandlerWithEventNameAndEventBody(
      AudioEvent.ROUTE_CHANGE.ordinal,
      mapOf("reason" to reason),
    )
  }

  private fun runOnMain(action: () -> Unit) {
    if (Looper.myLooper() == mainHandler.looper) {
      action()
    } else {
      mainHandler.post(action)
    }
  }

  fun activelyReclaimSession(enabled: Boolean) {
    // do nothing on android
  }

  fun observeVolumeChanges(observe: Boolean) {
    if (observe) {
      volumeChanges.register()
    } else {
      volumeChanges.unregister()
    }
  }

  fun requestRecordingPermissions(permissionListener: PermissionListener) {
    val permissionAwareActivity = reactContext.get()!!.currentActivity as PermissionAwareActivity
    permissionAwareActivity.requestPermissions(
      arrayOf(Manifest.permission.RECORD_AUDIO),
      RECORDING_REQUEST_CODE,
      permissionListener,
    )
  }

  fun checkRecordingPermissions(): String = permissionStatus(Manifest.permission.RECORD_AUDIO)

  fun requestNotificationPermissions(permissionListener: PermissionListener) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      val permissionAwareActivity = reactContext.get()!!.currentActivity as PermissionAwareActivity
      permissionAwareActivity.requestPermissions(
        arrayOf(Manifest.permission.POST_NOTIFICATIONS),
        PermissionRequestListener.NOTIFICATION_REQUEST_CODE,
        permissionListener,
      )
    } else {
      // For Android < 13, permission is granted by default
      permissionListener.onRequestPermissionsResult(
        PermissionRequestListener.NOTIFICATION_REQUEST_CODE,
        arrayOf(Manifest.permission.POST_NOTIFICATIONS),
        intArrayOf(PackageManager.PERMISSION_GRANTED),
      )
    }
  }

  fun checkNotificationPermissions(): String =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      permissionStatus(Manifest.permission.POST_NOTIFICATIONS)
    } else {
      // Granted at install time before Android 13.
      "Granted"
    }

  /**
   * "Denied" when the user refused and may still be asked again; "Undetermined" when never asked
   * or after "Don't ask again", matching iOS, so the caller decides whether to request.
   */
  private fun permissionStatus(permission: String): String {
    val context = reactContext.get()!!
    val activity = context.currentActivity

    return when {
      context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED -> "Granted"
      activity != null && ActivityCompat.shouldShowRequestPermissionRationale(activity, permission) -> "Denied"
      else -> "Undetermined"
    }
  }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun createChannel() {
    val notificationManager =
      reactContext.get()?.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager

    val channel =
      NotificationChannel(CHANNEL_ID, "Audio manager", NotificationManager.IMPORTANCE_LOW).apply {
        description = "Audio manager"
        setShowBadge(false)
        lockscreenVisibility = NotificationCompat.VISIBILITY_PUBLIC
      }
    notificationManager.createNotificationChannel(channel)
  }

  @RequiresApi(Build.VERSION_CODES.O)
  fun getDevicesInfo(): ReadableMap {
    val inputs = inputRouter.recordableInputs()
    val currentInputDeviceId = inputRouter.currentInputDeviceId

    return Arguments.createMap().apply {
      putArray("currentInputs", inputs.filter { it.id == currentInputDeviceId }.toDeviceArray())
      putArray("currentOutputs", Arguments.createArray())
      putArray("availableInputs", inputs.toDeviceArray())
      putArray("availableOutputs", audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).asIterable().toDeviceArray())
    }
  }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun Iterable<AudioDeviceInfo>.toDeviceArray(): WritableArray =
    Arguments.createArray().also { array -> forEach { array.pushMap(describeDevice(it)) } }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun describeDevice(device: AudioDeviceInfo): WritableMap =
    Arguments.createMap().apply {
      putString("id", device.id.toString())
      putString("name", deviceName(device))
      putString("category", parseDeviceCategory(device))
    }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun deviceName(device: AudioDeviceInfo): String =
    // Built-in mics share one product name and differ only by address (bottom, back, top).
    if (device.type == AudioDeviceInfo.TYPE_BUILTIN_MIC && device.address.isNotEmpty()) {
      "${device.productName} (${device.address})"
    } else {
      device.productName.toString()
    }

  @RequiresApi(Build.VERSION_CODES.O)
  fun parseDeviceCategory(device: AudioDeviceInfo): String =
    when (device.type) {
      AudioDeviceInfo.TYPE_BUILTIN_MIC -> "Built-in Mic"
      AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> "Built-in Earpiece"
      AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "Built-in Speaker"
      AudioDeviceInfo.TYPE_WIRED_HEADSET -> "Wired Headset"
      AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "Wired Headphones"
      AudioDeviceInfo.TYPE_BLUETOOTH_A2DP -> "Bluetooth A2DP"
      AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> "Bluetooth SCO"
      AudioDeviceInfo.TYPE_BLE_HEADSET -> "Bluetooth LE Headset"
      AudioDeviceInfo.TYPE_BLE_SPEAKER -> "Bluetooth LE Speaker"
      AudioDeviceInfo.TYPE_USB_DEVICE -> "USB Device"
      AudioDeviceInfo.TYPE_USB_HEADSET -> "USB Headset"
      AudioDeviceInfo.TYPE_USB_ACCESSORY -> "USB Accessory"
      else -> "Other (${device.type})"
    }

  // Notification system methods
  @RequiresPermission(Manifest.permission.POST_NOTIFICATIONS)
  fun showNotification(
    type: String,
    key: String,
    options: ReadableMap?,
  ) {
    notificationRegistry.showNotification(key, type, options)
  }

  fun hideNotification(key: String) {
    notificationRegistry.hideNotification(key)
  }

  /**
   * Used by the  notification stop action, which also
   * unwinds the foreground service through the registry's unsubscribe path.
   */
  fun hideRecordingNotification() {
    if (!::notificationRegistry.isInitialized) {
      return
    }
    notificationRegistry.hideNotification(RecordingNotification.ID)
  }

  /**
   * Used by native-initiated pause/resume, which can't go through [showNotification] — there
   * is no JS to supply options.
   */
  fun setRecordingNotificationPaused(paused: Boolean) {
    if (!::notificationRegistry.isInitialized) {
      return
    }
    notificationRegistry.updateRecordingNotificationPausedState(paused)
  }

  fun isNotificationActive(key: String): Boolean = notificationRegistry.isNotificationActive(key)
}
