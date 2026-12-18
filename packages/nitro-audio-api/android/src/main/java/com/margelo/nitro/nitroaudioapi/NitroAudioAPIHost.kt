package com.margelo.nitro.nitroaudioapi

import android.annotation.SuppressLint
import android.content.Context
import androidx.annotation.Keep
import com.margelo.nitroui.runtime.NitroActivity
import com.margelo.nitroui.runtime.NitroActivityInitializer
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.AudioSystem
import java.lang.ref.WeakReference

/** What NitroUI gives a module on Android: the activity, before JavaScript starts. See `nitroUI` in package.json. */
object NitroAudioAPIHost : NitroActivityInitializer {
  @Volatile
  private var activity = WeakReference<NitroActivity>(null)

  val currentActivity: NitroActivity? get() = activity.get()

  @SuppressLint("StaticFieldLeak") // The application's context.
  lateinit var applicationContext: Context
    private set

  override fun onCreate(activity: NitroActivity) {
    this.activity = WeakReference(activity)
    applicationContext = activity.applicationContext
  }

  /** Called from C++ (`AudioSystemHost.cpp`) on every install, so on every reload too. */
  @Keep
  @JvmStatic
  fun initialize(eventDispatcher: AudioEventDispatcher) =
    AudioSystem.initialize(eventDispatcher, applicationContext, BitmapArtworkLoader(applicationContext))
}
