package com.margelo.nitro.app.shaderbackdrop

import android.os.Handler
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import androidx.core.view.doOnPreDraw

class HybridShaderBackdrop : HybridShaderBackdropSpec() {
  private val mainThread = Handler(Looper.getMainLooper())
  private var view: BackdropView? = null

  override fun attach() = onMain {
    val content = ShaderBackdropInitializer.currentActivity
      ?.findViewById<ViewGroup>(android.R.id.content)
    // The app's views sit in the same container, so they have to let the backdrop through. A new
    // screen gets its size just before it is drawn.
    content?.doOnPreDraw { clearFullScreenBackgrounds(content, content) }
    if (view == null && content != null) {
      view = BackdropView(content.context).also { content.addView(it, 0) }
    }
  }

  override fun detach() = onMain {
    view?.let { (it.parent as? ViewGroup)?.removeView(it) }
    view = null
  }

  override fun pulse(strength: Double) = onMain { view?.pulse(strength.toFloat()) }

  override fun ripple(x: Double, y: Double, strength: Double) = onMain {
    view?.ripple(x.toFloat(), y.toFloat(), strength.toFloat())
  }

  override fun setMood(energy: Double, hue: Double, gloom: Double) = onMain {
    view?.setMood(energy.toFloat(), hue.toFloat(), gloom.toFloat())
  }

  private fun clearFullScreenBackgrounds(group: ViewGroup, screen: View) {
    for (index in 0 until group.childCount) {
      val child = group.getChildAt(index)
      if (child is ViewGroup && child.width == screen.width && child.height == screen.height) {
        child.background = null
        clearFullScreenBackgrounds(child, screen)
      }
    }
  }

  private fun onMain(work: () -> Unit) {
    if (Looper.myLooper() == Looper.getMainLooper()) work() else mainThread.post(work)
  }

  companion object : HybridShaderBackdropSpec.Companion {
    override fun constructor() = HybridShaderBackdrop()
  }
}
