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

// BuildConfig flags are constants of this build, but each app build sets them its own way.
@Suppress("SimplifyBooleanWithConstants")
@OptIn(FrameworkAPI::class)
@ReactModule(name = AudioAPIModule.NAME)
class AudioAPIModule(
  reactContext: ReactApplicationContext,
) : NativeAudioAPIModuleSpec(reactContext) {
  companion object {
    const val NAME = NativeAudioAPIModuleSpec.NAME
    private const val INPUT_DEVICE_ERROR = "E_INPUT_DEVICE"
    private const val RECORDING_DISABLED_ERROR = "E_RECORDER_DISABLED"
    private const val NOTIFICATION_ERROR = "E_NOTIFICATION"
    private const val SESSION_ACTIVATION_ERROR = "SessionActivationError"

    /** The permission dialog could not be shown, e.g. with no foreground activity. */
    private const val PERMISSION_REQUEST_ERROR = "E_PERMISSION_REQUEST"
    private const val RECORDING_DISABLED_MESSAGE =
      "Recording is unavailable: react-native-audio-api was built with \"disableAudioRecorder\": true."
    private const val NOT_INITIALIZED_ERROR = "E_NOT_INITIALIZED"
    private const val NOT_INITIALIZED_MESSAGE = "The audio system is not initialized: the module is not installed or was invalidated."

    /** For synchronous calls, where the error reaches JS as an exception. */
    private fun <T : Any> ready(component: T?): T = checkNotNull(component) { NOT_INITIALIZED_MESSAGE }

    private fun Promise?.rejectNotInitialized() {
      this?.reject(NOT_INITIALIZED_ERROR, NOT_INITIALIZED_MESSAGE)
    }

    /** The callback a session call reports to: null resolves, an error message rejects with [errorCode]. */
    private fun Promise?.settle(errorCode: String): (String?) -> Unit =
      { error -> if (error == null) this?.resolve(null) else this?.reject(errorCode, error) }

    /** Resolves once [operation] returns, rejects with [NOTIFICATION_ERROR] if it throws. */
    private inline fun Promise?.settleNotification(
      failureMessage: String,
      operation: () -> Unit,
    ) {
      try {
        operation()
        this?.resolve(null)
      } catch (e: Exception) {
        this?.reject(NOTIFICATION_ERROR, e.message ?: failureMessage, e)
      }
    }

    private inline fun Promise.unlessRecordingDisabled(block: () -> Unit) =
      if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) reject(RECORDING_DISABLED_ERROR, RECORDING_DISABLED_MESSAGE) else block()
  }

  val reactContext: WeakReference<ReactApplicationContext> = WeakReference(reactContext)

  /** Independent of [install] and of [AudioSystem]: JS may ask before installing. */
  private val permissions =
    AudioPermissions(reactContext.applicationContext) { this.reactContext.get()?.currentActivity }

  private lateinit var mHybridData: HybridData

  private external fun initHybrid(
    jsContext: Long,
    callInvoker: CallInvokerHolderImpl,
  ): HybridData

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

  override fun getDevicePreferredSampleRate(): Double = ready(AudioSystem.session).preferredSampleRate()

  override fun isFfmpegEnabled(): Boolean = BuildConfig.RN_AUDIO_API_FFMPEG_ENABLED

  override fun setAudioSessionActivity(
    enabled: Boolean,
    promise: Promise?,
  ) {
    val session = AudioSystem.session ?: return promise.rejectNotInitialized()
    session.setActivity(enabled, promise.settle(SESSION_ACTIVATION_ERROR))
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
    AudioSystem.session?.setSystemOptions(AndroidAudioMode.fromJs(android?.optionalString("mode")), communicationDevice)
  }

  private fun ReadableMap.optionalString(key: String): String? = if (hasKey(key)) getString(key) else null

  /** Android has no session to hand over to the app. */
  override fun disableSessionManagement() = Unit

  override fun observeAudioInterruptions(
    focusType: String?,
    enabled: Boolean,
  ) {
    AudioSystem.session?.observeInterruptions(AudioFocusType.fromJs(focusType), enabled)
  }

  override fun observeRecordingInterruptions(enabled: Boolean) {
    AudioSystem.session?.observeRecordingInterruptions(enabled)
  }

  override fun isRecordingInterrupted(): Boolean = AudioSystem.session?.isRecordingSilenced() ?: false

  /** iOS only: Android gives focus back to the app by itself. */
  override fun activelyReclaimSession(enabled: Boolean) = Unit

  override fun observeVolumeChanges(enabled: Boolean) {
    AudioSystem.session?.observeVolumeChanges(enabled)
  }

  override fun getSystemVolume(): Double = ready(AudioSystem.session).systemVolume()

  override fun requestRecordingPermissions(promise: Promise) =
    promise.unlessRecordingDisabled { permissions.requestRecording { promise.settle(it) } }

  override fun checkRecordingPermissions(promise: Promise) =
    promise.unlessRecordingDisabled { promise.resolve(permissions.checkRecording().jsName) }

  override fun requestNotificationPermissions(promise: Promise) = permissions.requestNotifications { promise.settle(it) }

  override fun checkNotificationPermissions(promise: Promise) = promise.resolve(permissions.checkNotifications().jsName)

  private fun Promise.settle(result: Result<PermissionStatus>) =
    result.fold(
      onSuccess = { resolve(it.jsName) },
      onFailure = { reject(PERMISSION_REQUEST_ERROR, it.message, it) },
    )

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getDevicesInfo(promise: Promise) {
    val routing = AudioSystem.routing ?: return promise.rejectNotInitialized()
    val devices = routing.devicesInfo()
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
    val routing = AudioSystem.routing ?: return promise.rejectNotInitialized()
    val device = deviceId?.let(routing::findInputDevice)
    when {
      deviceId != null && device == null -> promise?.reject(INPUT_DEVICE_ERROR, "Input device with id $deviceId not found")
      !routing.setPreferredInputDevice(device) ->
        promise?.reject(INPUT_DEVICE_ERROR, "The running recording could not continue on the selected input device.")
      else -> promise?.resolve(null)
    }
  }

  override fun setCommunicationDevice(
    device: String?,
    promise: Promise?,
  ) {
    val communicationDevice = device?.let(CommunicationDevice::fromJs)
    val session = AudioSystem.session
    when {
      Build.VERSION.SDK_INT < Build.VERSION_CODES.S ->
        promise?.reject("E_UNSUPPORTED", "Communication-device routing requires Android 12 (API 31) or later")
      device == null -> promise?.reject("E_INVALID_COMMUNICATION_DEVICE", "A communication device is required")
      communicationDevice == null -> promise?.reject("E_COMMUNICATION_DEVICE", CommunicationDevice.unsupportedMessage(device))
      session == null -> promise.rejectNotInitialized()
      else -> session.setCommunicationDevice(communicationDevice, promise.settle("E_COMMUNICATION_DEVICE"))
    }
  }

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getCommunicationDevice(promise: Promise?) {
    val session = AudioSystem.session ?: return promise.rejectNotInitialized()
    session.getCommunicationDevice { device -> promise?.resolve(device?.let(AudioDeviceDescriptions::describe)) }
  }

  // Notification system methods
  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  override fun showNotification(
    type: String?,
    key: String?,
    options: ReadableMap?,
    promise: Promise?,
  ) {
    if (type == null || key == null) {
      promise?.reject(NOTIFICATION_ERROR, "Type and key are required")
      return
    }
    if (type == "recording" && BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      promise?.reject(RECORDING_DISABLED_ERROR, RECORDING_DISABLED_MESSAGE)
      return
    }
    val notifications = AudioSystem.notifications ?: return promise.rejectNotInitialized()
    promise.settleNotification("Failed to show notification") { notifications.show(type, key, options?.toHashMap()) }
  }

  override fun hideNotification(
    key: String?,
    promise: Promise?,
  ) {
    if (key == null) {
      promise?.reject(NOTIFICATION_ERROR, "Key is required")
      return
    }
    val notifications = AudioSystem.notifications ?: return promise.rejectNotInitialized()
    promise.settleNotification("Failed to hide notification") { notifications.hide(key) }
  }

  override fun readAndroidReleaseAssetBytesAsBase64(
    assetPath: String?,
    promise: Promise?,
  ) {
    if (assetPath.isNullOrBlank()) {
      promise?.reject("E_INVALID_ASSET", "Asset path is empty")
      return
    }
    val appContext = reactContext.get()?.applicationContext
    if (appContext == null) {
      promise?.reject("E_NO_CONTEXT", "React context unavailable")
      return
    }
    thread(name = "rnaa-read-release-asset") {
      try {
        val bytes = readAndroidBundledAssetBytes(appContext, assetPath)
        if (bytes == null || bytes.isEmpty()) {
          promise?.reject("E_READ_ASSET", "Could not read asset bytes")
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
    // As given, then without the extension, which a raw resource's name drops.
    val resId =
      sequenceOf(assetPath, assetPath.substringBeforeLast('.'))
        .distinct()
        .map { context.resources.getIdentifier(it, "raw", context.packageName) }
        .firstOrNull { it != 0 } ?: return null
    return context.resources.openRawResource(resId).use { it.readBytes() }
  }
}
