package com.swmansion.audioapi.system

import android.Manifest
import android.app.Activity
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
import androidx.core.content.ContextCompat
import com.swmansion.audioapi.system.notification.ArtworkLoader
import com.swmansion.audioapi.system.notification.NotificationOptions
import com.swmansion.audioapi.system.notification.NotificationRegistry
import com.swmansion.audioapi.system.notification.PlaybackNotification
import com.swmansion.audioapi.system.notification.PlaybackNotificationReceiver
import com.swmansion.audioapi.system.notification.RecordingNotification
import java.lang.ref.WeakReference

object MediaSessionManager {
  private lateinit var context: Context
  const val CHANNEL_ID = "react-native-audio-api"

  private lateinit var audioManager: AudioManager
  private lateinit var audioFocusListener: AudioFocusListener
  private lateinit var volumeChangeListener: VolumeChangeListener
  private lateinit var deviceChangeListener: DeviceChangeListener
  private lateinit var playbackNotificationReceiver: PlaybackNotificationReceiver

  private val mainHandler = Handler(Looper.getMainLooper())
  private lateinit var communicationSession: CommunicationSession

  lateinit var inputRouter: AudioInputRouter
    private set

  /** Whether [volumeChangeListener] is registered; unregistering a receiver twice throws. */
  private var observesVolumeChanges = false

  // New notification system
  private lateinit var notificationRegistry: NotificationRegistry

  /**
   * @param context Any context of the app; the manager keeps its application context.
   * @param artworkLoader Loads playback notification artwork; see [ArtworkLoader].
   */
  fun initialize(
    context: Context,
    artworkLoader: ArtworkLoader,
  ) {
    this.context = context.applicationContext
    this.audioManager = this.context.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    ForegroundServiceManager.initialize(this.context)

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      createChannel()
    }

    this.playbackNotificationReceiver = PlaybackNotificationReceiver()

    // Register PlaybackNotificationReceiver
    val playbackFilter = IntentFilter(PlaybackNotificationReceiver.ACTION_NOTIFICATION_DISMISSED)
    playbackFilter.addAction(PlaybackNotification.MEDIA_BUTTON)
    playbackFilter.addAction(PlaybackNotificationReceiver.ACTION_SKIP_FORWARD)
    playbackFilter.addAction(PlaybackNotificationReceiver.ACTION_SKIP_BACKWARD)

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      this.context.registerReceiver(playbackNotificationReceiver, playbackFilter, Context.RECEIVER_NOT_EXPORTED)
    } else {
      ContextCompat.registerReceiver(
        this.context,
        playbackNotificationReceiver,
        playbackFilter,
        ContextCompat.RECEIVER_NOT_EXPORTED,
      )
    }

    this.audioFocusListener =
      AudioFocusListener(WeakReference(this.audioManager), mainHandler) {
        communicationSession.isActive
      }
    this.communicationSession =
      CommunicationSession(this.audioManager, this.audioFocusListener, mainHandler, ::emitRouteChange)
    this.volumeChangeListener = VolumeChangeListener(WeakReference(this.audioManager))
    this.inputRouter =
      AudioInputRouter(this.audioManager, BluetoothScoLink(this.audioManager, WeakReference(this.context)), ::dispatchRouteChange)
    this.deviceChangeListener = DeviceChangeListener()
    this.audioManager.registerAudioDeviceCallback(deviceChangeListener, Handler(Looper.getMainLooper()))

    // Initialize new notification system
    this.notificationRegistry = NotificationRegistry(this.context, artworkLoader)
  }

  fun dispatchRouteChange(reason: RouteChangeReason) = emitRouteChange(reason.eventName)

  /** The system output volume on the volumeChange event's own scale:
   * STREAM_MUSIC volume as a 0..1 fraction of its maximum. */
  fun getSystemVolume(): Double {
    val current = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC).toDouble()
    val max = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).toDouble()
    return if (max > 0) current / max else 0.0
  }

  fun getDevicePreferredSampleRate(): Double {
    val sampleRate = this.audioManager.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE)
    return sampleRate.toDouble()
  }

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
  fun getCommunicationDevice(onComplete: (Map<String, String>?) -> Unit) {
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

    if (::volumeChangeListener.isInitialized) {
      observeVolumeChanges(false)
    }

    if (::playbackNotificationReceiver.isInitialized) {
      context.unregisterReceiver(playbackNotificationReceiver)
    }

    if (::deviceChangeListener.isInitialized) {
      audioManager.unregisterAudioDeviceCallback(deviceChangeListener)
    }

    if (::inputRouter.isInitialized) {
      inputRouter.cleanup()
    }
  }

  private fun emitRouteChange(reason: String) {
    NativeAudioEvents.dispatch(
      AudioEvent.ROUTE_CHANGE,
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
    if (observe == observesVolumeChanges) {
      return
    }

    if (observe) {
      ContextCompat.registerReceiver(
        context,
        volumeChangeListener,
        volumeChangeListener.getIntentFilter(),
        ContextCompat.RECEIVER_NOT_EXPORTED,
      )
    } else {
      context.unregisterReceiver(volumeChangeListener)
    }

    observesVolumeChanges = observe
  }

  /** @param activity The foreground activity, which tells "denied" from "never asked". */
  fun checkRecordingPermissions(activity: Activity?): String = checkPermission(Manifest.permission.RECORD_AUDIO, activity)

  fun checkNotificationPermissions(activity: Activity?): String =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      checkPermission(Manifest.permission.POST_NOTIFICATIONS, activity)
    } else {
      // Granted by default before Android 13
      "Granted"
    }

  private fun checkPermission(
    permission: String,
    activity: Activity?,
  ): String {
    if (context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) {
      return "Granted"
    }

    // Permission not granted - check if we should show rationale
    if (activity != null && ActivityCompat.shouldShowRequestPermissionRationale(activity, permission)) {
      // User previously denied but didn't select "Don't ask again"
      return "Denied"
    }

    // Either never asked OR user selected "Don't ask again"
    // Return "Undetermined" to match iOS behavior and let caller decide to request
    return "Undetermined"
  }

  /** The status a permission request resolves with, from its grant results. */
  fun permissionRequestStatus(grantResults: IntArray): String =
    when {
      grantResults.isEmpty() -> "Undetermined"
      grantResults[0] == PackageManager.PERMISSION_GRANTED -> "Granted"
      else -> "Denied"
    }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun createChannel() {
    val notificationManager =
      context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager

    val mChannel =
      NotificationChannel(CHANNEL_ID, "Audio manager", NotificationManager.IMPORTANCE_LOW)
    mChannel.description = "Audio manager"
    mChannel.setShowBadge(false)
    mChannel.lockscreenVisibility = NotificationCompat.VISIBILITY_PUBLIC
    notificationManager.createNotificationChannel(mChannel)
  }

  @RequiresApi(Build.VERSION_CODES.O)
  fun getDevicesInfo(): Map<String, List<Map<String, String>>> {
    val currentInputDeviceId = inputRouter.currentInputDeviceId
    val availableInputs = inputRouter.recordableInputs()

    return mapOf(
      "currentInputs" to availableInputs.filter { it.id == currentInputDeviceId }.map(::describeDevice),
      "currentOutputs" to emptyList(),
      "availableInputs" to availableInputs.map(::describeDevice),
      "availableOutputs" to audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).map(::describeDevice),
    )
  }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun describeDevice(device: AudioDeviceInfo): Map<String, String> =
    mapOf(
      "id" to device.id.toString(),
      "name" to deviceName(device),
      "category" to parseDeviceCategory(device),
    )

  @RequiresApi(Build.VERSION_CODES.O)
  private fun deviceName(device: AudioDeviceInfo): String {
    val productName = device.productName.toString()

    if (device.type != AudioDeviceInfo.TYPE_BUILTIN_MIC || device.address.isEmpty()) {
      return productName
    }

    return "$productName (${device.address})"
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
    options: NotificationOptions?,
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
