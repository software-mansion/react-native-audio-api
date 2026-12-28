package com.swmansion.audioapi

import android.media.AudioDeviceInfo
import android.os.Build
import android.util.Base64
import androidx.annotation.RequiresApi
import androidx.annotation.RequiresPermission
import com.facebook.jni.HybridData
import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.Promise
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.bridge.ReadableMap
import com.facebook.react.bridge.WritableArray
import com.facebook.react.bridge.WritableMap
import com.facebook.react.common.annotations.FrameworkAPI
import com.facebook.react.module.annotations.ReactModule
import com.facebook.react.turbomodule.core.CallInvokerHolderImpl
import com.swmansion.audioapi.system.AudioAPIError
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.AudioPermissions
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.PermissionStatus
import com.swmansion.audioapi.system.routing.AudioDeviceDescription
import java.lang.ref.WeakReference
import kotlin.concurrent.thread

/** Adapts the library to React Native: [AudioSystem] does the work, this converts arguments and settles promises. */
@OptIn(FrameworkAPI::class)
@ReactModule(name = AudioAPIModule.NAME)
class AudioAPIModule(
  reactContext: ReactApplicationContext,
) : NativeAudioAPIModuleSpec(reactContext) {
  companion object {
    const val NAME = NativeAudioAPIModuleSpec.NAME

    /** Keeps [AudioSystem]'s `initialize` and `cleanup` from running at once, which it leaves to its host. */
    private val liveModuleLock = Any()

    /**
     * The module whose install is live, guarded by [liveModuleLock]. An app with two React hosts
     * has two modules and the later install wins, so only this one cleans up.
     */
    private var liveModule: WeakReference<AudioAPIModule>? = null

    /**
     * Resolves with [toJs] of the value, null by default, or rejects with the failure's code. The
     * rejection's native stack is the cause's when there is one, where the failure started.
     */
    private fun <T> Promise?.settle(
      result: Result<T>,
      toJs: (T) -> Any? = { null },
    ) {
      result.fold(
        onSuccess = { value -> this?.resolve(toJs(value)) },
        onFailure = { error ->
          val code = (error as? AudioAPIError)?.code ?: AudioAPIError.UNKNOWN_CODE
          this?.reject(code, error.message, error.cause ?: error)
        },
      )
    }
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

  private external fun createEventDispatcher(): AudioEventDispatcher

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
    synchronized(liveModuleLock) {
      AudioSystem.initialize(createEventDispatcher(), context.applicationContext, FrescoArtworkLoader(reactContext))
      liveModule = WeakReference(this)
    }
    injectJSIBindings()

    return true
  }

  override fun invalidate() {
    synchronized(liveModuleLock) {
      if (liveModule?.get() === this) {
        AudioSystem.cleanup()
        liveModule = null
      }
    }
  }

  override fun getDevicePreferredSampleRate(): Double = AudioSystem.devicePreferredSampleRate()

  override fun isFfmpegEnabled(): Boolean = BuildConfig.RN_AUDIO_API_FFMPEG_ENABLED

  override fun setAudioSessionActivity(
    enabled: Boolean,
    promise: Promise?,
  ) = AudioSystem.setSessionActivity(enabled) { promise.settle(it) }

  /** The iOS options are AVAudioSession settings and have no Android counterpart. */
  override fun setSystemOptions(
    ios: ReadableMap?,
    android: ReadableMap?,
  ) = AudioSystem.setSystemOptions(
    mode = android?.getString("mode"),
    communicationDevice = android?.getString("communicationDevice"),
  )

  /** Android has no session to hand over to the app. */
  override fun disableSessionManagement() = Unit

  override fun observeAudioInterruptions(
    focusType: String?,
    enabled: Boolean,
  ) = AudioSystem.observeAudioInterruptions(focusType, enabled)

  override fun observeRecordingInterruptions(enabled: Boolean) = AudioSystem.observeRecordingInterruptions(enabled)

  override fun isRecordingInterrupted(): Boolean = AudioSystem.isRecordingInterrupted()

  /** iOS only: Android gives focus back to the app by itself. */
  override fun activelyReclaimSession(enabled: Boolean) = Unit

  override fun observeVolumeChanges(enabled: Boolean) = AudioSystem.observeVolumeChanges(enabled)

  override fun getSystemVolume(): Double = AudioSystem.systemVolume()

  override fun requestRecordingPermissions(promise: Promise) = permissions.requestRecording { promise.settle(it, PermissionStatus::jsName) }

  override fun checkRecordingPermissions(promise: Promise) =
    promise.settle(runCatching { permissions.checkRecording() }, PermissionStatus::jsName)

  override fun requestNotificationPermissions(promise: Promise) =
    permissions.requestNotifications { promise.settle(it, PermissionStatus::jsName) }

  override fun checkNotificationPermissions(promise: Promise) = promise.resolve(permissions.checkNotifications().jsName)

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getDevicesInfo(promise: Promise) =
    promise.settle(runCatching { AudioSystem.devicesInfo() }) { devices ->
      Arguments.createMap().apply {
        putArray("currentInputs", devices.currentInputs.toWritableArray())
        putArray("currentOutputs", Arguments.createArray())
        putArray("availableInputs", devices.availableInputs.toWritableArray())
        putArray("availableOutputs", devices.availableOutputs.toWritableArray())
      }
    }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun List<AudioDeviceInfo>.toWritableArray(): WritableArray =
    Arguments.createArray().also { array -> forEach { array.pushMap(it.toWritableMap()) } }

  @RequiresApi(Build.VERSION_CODES.O)
  private fun AudioDeviceInfo.toWritableMap(): WritableMap {
    val description = AudioDeviceDescription(this)
    return Arguments.createMap().apply {
      putString("id", description.id)
      putString("name", description.name)
      putString("category", description.category)
    }
  }

  override fun setInputDevice(
    deviceId: String?,
    promise: Promise?,
  ) = AudioSystem.setInputDevice(deviceId) { promise.settle(it) }

  override fun setCommunicationDevice(
    device: String?,
    promise: Promise?,
  ) = AudioSystem.setCommunicationDevice(device) { promise.settle(it) }

  @RequiresApi(Build.VERSION_CODES.O)
  override fun getCommunicationDevice(promise: Promise?) =
    AudioSystem.getCommunicationDevice { result ->
      promise.settle(result) { device -> device?.toWritableMap() }
    }

  @RequiresPermission(android.Manifest.permission.POST_NOTIFICATIONS)
  override fun showNotification(
    type: String?,
    key: String?,
    options: ReadableMap?,
    promise: Promise?,
  ) = promise.settle(runCatching { AudioSystem.showNotification(type, key, options?.toHashMap()) })

  override fun hideNotification(
    key: String?,
    promise: Promise?,
  ) = promise.settle(runCatching { AudioSystem.hideNotification(key) })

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
