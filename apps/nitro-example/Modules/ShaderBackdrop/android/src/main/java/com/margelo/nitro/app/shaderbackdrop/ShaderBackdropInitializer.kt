package com.margelo.nitro.app.shaderbackdrop

import com.margelo.nitroui.runtime.NitroActivity
import com.margelo.nitroui.runtime.NitroActivityInitializer
import java.lang.ref.WeakReference

/** Keeps the activity the backdrop attaches to. Declared in package.json. */
object ShaderBackdropInitializer : NitroActivityInitializer {
  private var activity: WeakReference<NitroActivity>? = null

  val currentActivity: NitroActivity?
    get() = activity?.get()

  override fun onCreate(activity: NitroActivity) {
    this.activity = WeakReference(activity)
  }
}
