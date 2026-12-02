package com.margelo.nitro.nitroaudioapi

import android.content.Context
import com.margelo.nitroui.runtime.NitroActivity
import com.margelo.nitroui.runtime.NitroActivityInitializer
import com.swmansion.audioapi.system.AudioSystem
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

  /** Set before JavaScript starts; see [onCreate]. */
  lateinit var applicationContext: Context
    private set

  override fun onCreate(activity: NitroActivity) {
    this.activity = WeakReference(activity)
    // The managers are process-wide; activity recreation calls this again.
    if (isInitialized) {
      return
    }
    applicationContext = activity.applicationContext
    AudioSystem.initialize(applicationContext, BitmapArtworkLoader(applicationContext))
    isInitialized = true
  }
}
