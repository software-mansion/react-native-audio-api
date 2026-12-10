package com.swmansion.audioapi

import android.content.Context
import android.util.Base64
import com.facebook.jni.HybridData
import com.facebook.react.bridge.Promise
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.common.annotations.FrameworkAPI
import com.facebook.react.module.annotations.ReactModule
import com.facebook.react.turbomodule.core.CallInvokerHolderImpl
import com.swmansion.audioapi.system.AudioPermissions
import com.swmansion.audioapi.system.AudioSystem
import com.swmansion.audioapi.system.PermissionStatus
import com.swmansion.audioapi.system.notification.ArtworkLoader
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
    private const val PERMISSION_ERROR = "E_PERMISSION"

    /** The permission dialog could not be shown, e.g. with no foreground activity. */
    private const val PERMISSION_REQUEST_ERROR = "E_PERMISSION_REQUEST"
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
    applicationContext: Context,
    artworkLoader: ArtworkLoader,
  ): HybridData

  @OptIn(markerClass = [FrameworkAPI::class])
  private external fun installNative()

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

    mHybridData = initHybrid(jsContext, jsCallInvokerHolder, context.applicationContext, ArtworkLoader(reactContext))
    installNative()

    return true
  }

  override fun invalidate() {
    // Destroys the native module now rather than at garbage collection; its teardown detaches
    // the runtime, which returns the Kotlin `AudioSystem` to idle.
    if (::mHybridData.isInitialized) {
      mHybridData.resetNative()
    }
  }

  override fun isFfmpegEnabled(): Boolean = BuildConfig.RN_AUDIO_API_FFMPEG_ENABLED

  override fun requestRecordingPermissions(promise: Promise) {
    if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      promise.reject(PERMISSION_ERROR, AudioSystem.RECORDING_DISABLED_MESSAGE)
      return
    }
    permissions.requestRecording { promise.settle(it) }
  }

  override fun checkRecordingPermissions(promise: Promise) {
    if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      promise.reject(PERMISSION_ERROR, AudioSystem.RECORDING_DISABLED_MESSAGE)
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
