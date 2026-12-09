package com.swmansion.audioapi

import android.os.Build
import android.util.Base64
import androidx.annotation.RequiresApi
import androidx.annotation.RequiresPermission
import com.facebook.jni.HybridData
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.Promise
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.bridge.ReadableMap
import com.facebook.react.common.annotations.FrameworkAPI
import com.facebook.react.module.annotations.ReactModule
import com.facebook.react.turbomodule.core.CallInvokerHolderImpl
import com.swmansion.audioapi.system.AudioPermissions
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.NativeRecorderControl
import com.swmansion.audioapi.system.PermissionStatus
import com.swmansion.audioapi.system.notification.ArtworkLoader
import com.swmansion.audioapi.system.session.AndroidAudioMode
import com.swmansion.audioapi.system.session.AudioFocusType
import com.swmansion.audioapi.system.session.CommunicationDevice
import java.lang.ref.WeakReference
import kotlin.concurrent.thread

@OptIn(FrameworkAPI::class)
@ReactModule(name = AudioAPIModule.NAME)
class AudioAPIModule(
  reactContext: ReactApplicationContext,
) : NativeAudioAPIModuleSpec(reactContext) {
  companion object {
    const val NAME = NativeAudioAPIModuleSpec.NAME
    private const val TAG = LogTag.PREFIX + "AudioAPIModule"
    private const val INPUT_DEVICE_ERROR = "E_INPUT_DEVICE"
    private const val RECORDING_DISABLED_ERROR = "E_RECORDER_DISABLED"

    /** The permission dialog could not be shown, e.g. with no foreground activity. */
    private const val PERMISSION_REQUEST_ERROR = "E_PERMISSION_REQUEST"
    private const val RECORDING_DISABLED_MESSAGE =
      "Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true."
  }

  val reactContext: WeakReference<ReactApplicationContext> = WeakReference(reactContext)

  /** Independent of [install] and of [AudioSystem]: JS may ask before installing. */
  private val permissions =
    AudioPermissions(reactContext.applicationContext) { this.reactContext.get()?.currentActivity }

  private lateinit var mHybridData: HybridData

  @OptIn(markerClass = [FrameworkAPI::class])
  private external fun initHybrid(
    jsContext: Long,
    callInvoker: CallInvokerHolderImpl,
  ): HybridData

  @OptIn(markerClass = [FrameworkAPI::class])
  private external fun injectJSIBindings()

  external fun invokeHandlerWithEventNameAndEventBody(
    eventOrdinal: Int,
    eventBody: Map<String, Any>,
  )

  init {
    try {
      System.loadLibrary("react-native-audio-api")
    } catch (exception: UnsatisfiedLinkError) {
      throw RuntimeException("Could not load native module AudioAPIModule", exception)
    }
  }

  @OptIn(markerClass = [FrameworkAPI::class])
  override fun install(): Boolean {
    val context = reactContext.get() ?: return false
    context.assertOnJSQueueThread()

    val jsContext = context.javaScriptContextHolder!!.get()
    val jsCallInvokerHolder = context.jsCallInvokerHolder as CallInvokerHolderImpl

    mHybridData = initHybrid(jsContext, jsCallInvokerHolder)
    AudioSystem.initialize(WeakReference(this), context.applicationContext, ArtworkLoader(reactContext))
    injectJSIBindings()

    return true
  }

  override fun invalidate() {
    // Before the cleanup below pulls the foreground service and input routing from under it.
    NativeRecorderControl.stop()
    AudioSystem.cleanup()
  }

  override fun getDevicePreferredSampleRate(): Double = AudioSystem.session.preferredSampleRate()

  override fun isFfmpegEnabled(): Boolean = BuildConfig.RN_AUDIO_API_FFMPEG_ENABLED

  override fun setAudioSessionActivity(
    enabled: Boolean,
    promise: Promise?,
  ) {
    AudioSystem.session.setActivity(enabled) { error ->
      if (error == null) promise?.resolve(null) else promise?.reject("E_AUDIO_SESSION_ACTIVITY", error)
    }
  }

  /** The iOS options are AVAudioSession settings and have no Android counterpart. */
  override fun setSystemOptions(
    ios: ReadableMap?,
    android: ReadableMap?,
  ) {
    val communicationDevice =
      android?.optionalString("communicationDevice")?.takeIf { it.isNotEmpty() }?.let { name ->
        CommunicationDevice.fromJs(name)?.let { Result.success(it) }
          ?: Result.failure(IllegalArgumentException(CommunicationDevice.unsupportedMessage(name)))
      }
    AudioSystem.session.setSystemOptions(AndroidAudioMode.fromJs(android?.optionalString("mode")), communicationDevice)
  }

  private fun ReadableMap.optionalString(key: String): String? = if (hasKey(key)) getString(key) else null

  override fun disableSessionManagement() {
    // nothing to do here
  }

  override fun observeAudioInterruptions(
    focusType: String?,
    enabled: Boolean,
  ) {
    AudioSystem.session.observeInterruptions(AudioFocusType.fromJs(focusType), enabled)
  }

  override fun activelyReclaimSession(enabled: Boolean) {
    // nothing to do on Android
  }

  override fun observeVolumeChanges(enabled: Boolean) {
    AudioSystem.session.observeVolumeChanges(enabled)
  }

  override fun getSystemVolume(): Double = AudioSystem.session.systemVolume()

  override fun requestRecordingPermissions(promise: Promise) {
    if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      promise.reject(RECORDING_DISABLED_ERROR, RECORDING_DISABLED_MESSAGE)
      return
    }
    permissions.requestRecording { promise.settle(it) }
  }

  override fun checkRecordingPermissions(promise: Promise) {
    if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      promise.reject(RECORDING_DISABLED_ERROR, RECORDING_DISABLED_MESSAGE)
      return
    }
    promise.resolve(permissions.checkRecording().jsName)
  }

  override fun requestNotificationPermissions(promise: Promise) = permissions.requestNotifications { promise.settle(it) }

  override fun checkNotificationPermissions(promise: Promise) = promise.resolve(permissions.checkNotifications().jsName)

  private fun Promise.settle(result: Result<PermissionStatus>) =
    result.fold(
      onSuccess = { resolve(it.jsName) },
      onFailure = { reject(PERMISSION_REQUEST_ERROR, it.message, it) },
    )

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getDevicesInfo(promise: Promise) {
    val devices = AudioSystem.routing.devicesInfo()
    promise.resolve(
      Arguments.createMap().apply {
        putArray("currentInputs", AudioDeviceDescriptions.describeAll(devices.currentInputs))
        putArray("currentOutputs", Arguments.createArray())
        putArray("availableInputs", AudioDeviceDescriptions.describeAll(devices.availableInputs))
        putArray("availableOutputs", AudioDeviceDescriptions.describeAll(devices.availableOutputs))
      },
    )
  }

  override fun setInputDevice(
    deviceId: String?,
    promise: Promise?,
  ) {
    val device = deviceId?.let { AudioSystem.routing.findInputDevice(it) }

    if (deviceId != null && device == null) {
      promise?.reject(INPUT_DEVICE_ERROR, "Input device with id $deviceId not found", null)
      return
    }

    if (!AudioSystem.routing.setPreferredInputDevice(device)) {
      promise?.reject(
        INPUT_DEVICE_ERROR,
        "The running recording could not continue on the selected input device.",
        null,
      )
      return
    }

    promise?.resolve(null)
  }

  override fun setCommunicationDevice(
    device: String?,
    promise: Promise?,
  ) {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
      promise?.reject("E_UNSUPPORTED", "Communication-device routing requires Android 12 (API 31) or later")
      return
    }
    if (device == null) {
      promise?.reject("E_INVALID_COMMUNICATION_DEVICE", "A communication device is required")
      return
    }
    val communicationDevice = CommunicationDevice.fromJs(device)
    if (communicationDevice == null) {
      promise?.reject("E_COMMUNICATION_DEVICE", CommunicationDevice.unsupportedMessage(device))
      return
    }

    AudioSystem.session.setCommunicationDevice(communicationDevice) { error ->
      if (error == null) {
        promise?.resolve(null)
      } else {
        promise?.reject("E_COMMUNICATION_DEVICE", error)
      }
    }
  }

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getCommunicationDevice(promise: Promise?) {
    AudioSystem.session.getCommunicationDevice { device -> promise?.resolve(device?.let(AudioDeviceDescriptions::describe)) }
  }

  // Notification system methods
  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  override fun showNotification(
    type: String?,
    key: String?,
    options: ReadableMap?,
    promise: Promise?,
  ) {
    val result = Arguments.createMap()
    try {
      if (type == null || key == null) {
        result.putBoolean("success", false)
        result.putString("error", "Type and key are required")
        promise?.resolve(result)
        return
      }

      if (type == "recording" && BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
        result.putBoolean("success", false)
        result.putString("error", RECORDING_DISABLED_MESSAGE)
        promise?.resolve(result)
        return
      }

      AudioSystem.notifications.show(type, key, options?.toHashMap())

      result.putBoolean("success", true)
      promise?.resolve(result)
    } catch (e: Exception) {
      result.putBoolean("success", false)
      result.putString("error", e.message ?: "Unknown error")
      promise?.resolve(result)
    }
  }

  override fun hideNotification(
    key: String?,
    promise: Promise?,
  ) {
    try {
      if (key == null) {
        val result = Arguments.createMap()
        result.putBoolean("success", false)
        result.putString("error", "Key is required")
        promise?.resolve(result)
        return
      }

      AudioSystem.notifications.hide(key)

      val result = Arguments.createMap()
      result.putBoolean("success", true)
      promise?.resolve(result)
    } catch (e: Exception) {
      val result = Arguments.createMap()
      result.putBoolean("success", false)
      result.putString("error", e.message ?: "Unknown error")
      promise?.resolve(result)
    }
  }

  override fun isNotificationActive(
    key: String?,
    promise: Promise?,
  ) {
    try {
      if (key == null) {
        promise?.resolve(false)
        return
      }

      val isActive = AudioSystem.notifications.isActive(key)
      promise?.resolve(isActive)
    } catch (_: Exception) {
      promise?.resolve(false)
    }
  }

  override fun readAndroidReleaseAssetBytesAsBase64(
    assetPath: String?,
    promise: Promise?,
  ) {
    if (assetPath.isNullOrBlank()) {
      promise?.reject("E_INVALID_ASSET", "Asset path is empty", null)
      return
    }
    val appContext = reactContext.get()?.applicationContext
    if (appContext == null) {
      promise?.reject("E_NO_CONTEXT", "React context unavailable", null)
      return
    }
    thread(name = "rnaa-read-release-asset") {
      try {
        val bytes = readAndroidBundledAssetBytes(appContext, assetPath)
        if (bytes == null || bytes.isEmpty()) {
          promise?.reject("E_READ_ASSET", "Could not read asset bytes", null)
          return@thread
        }
        promise?.resolve(Base64.encodeToString(bytes, Base64.NO_WRAP))
      } catch (e: Exception) {
        promise?.reject("E_READ_ASSET", e.message, e)
      }
    }
  }

  private fun readAndroidBundledAssetBytes(
    context: android.content.Context,
    assetPath: String,
  ): ByteArray? {
    val packageName = context.packageName

    var resId = context.resources.getIdentifier(assetPath, "raw", packageName)
    if (resId == 0 && assetPath.contains('.')) {
      val nameWithoutExt = assetPath.substringBeforeLast('.')
      resId = context.resources.getIdentifier(nameWithoutExt, "raw", packageName)
    }
    if (resId != 0) {
      context.resources.openRawResource(resId).use { return it.readBytes() }
    }
    return null
  }
}
