package com.margelo.nitro.app.shaderbackdrop

import android.os.Handler
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import androidx.core.view.doOnPreDraw
import androidx.fragment.app.FragmentActivity
import com.margelo.nitro.renderer.ActivityAttachment
import com.margelo.nitro.renderer.AndroidHost

class HybridShaderBackdrop : HybridShaderBackdropSpec(), ActivityAttachment {
  private val mainThread = Handler(Looper.getMainLooper())
  private var view: BackdropView? = null

  init {
    onMain { AndroidHost.register(this) }
  }

  override fun attach() = onMain {
    val content = ShaderBackdropInitializer.currentActivity
      ?.findViewById<ViewGroup>(android.R.id.content) ?: return@onMain
    // The app's views sit in the same container, so they have to let the backdrop through. A new
    // screen gets its size just before it is drawn.
    content.doOnPreDraw { clearFullScreenBackgrounds(content, content) }
    // The view moves between activities, so it must not hold on to one.
    val backdrop = view ?: BackdropView(content.context.applicationContext).also { view = it }
    if (backdrop.parent == null) content.addView(backdrop, 0)
  }

  override fun detach() = onMain {
    removeFromParent()
    view = null
  }

  /**
   * JavaScript survives the activity's recreation and doesn't call [attach] again. This is the first
   * moment to do it: until now, NitroUI requires its own container to be the activity's only view.
   */
  override fun onActivityAttached(activity: FragmentActivity) {
    if (view != null) attach()
  }

  override fun onActivityDetached() = removeFromParent()

  private fun removeFromParent() {
    view?.let { (it.parent as? ViewGroup)?.removeView(it) }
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
