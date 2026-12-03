package com.margelo.nitro.nitroaudioapi

import com.margelo.nitroui.runtime.NitroActivity
import com.margelo.nitroui.runtime.NitroActivityInitializer
import com.swmansion.audioapi.system.MediaSessionManager
import com.swmansion.audioapi.system.NativeFileInfo
import java.lang.ref.WeakReference

/**
 * Sets up the audio API's Android managers before JavaScript starts, as React Native's
 * `AudioAPIModule.install()` does. Declared in package.json (`nitroUI.android.activityInitializer`).
 */
object NitroAudioAPIInitializer : NitroActivityInitializer {
  private var isInitialized = false

  @Volatile
  private var activity: WeakReference<NitroActivity>? = null

  /** The latest activity, for what needs one: permission requests and their rationale checks. */
  val currentActivity: NitroActivity?
    get() = activity?.get()

  override fun onCreate(activity: NitroActivity) {
    this.activity = WeakReference(activity)
    // The managers are process-wide; activity recreation calls this again.
    if (isInitialized) {
      return
    }
    MediaSessionManager.initialize(activity, BitmapArtworkLoader(activity.applicationContext))
    NativeFileInfo.initialize(activity)
    isInitialized = true
  }
}
