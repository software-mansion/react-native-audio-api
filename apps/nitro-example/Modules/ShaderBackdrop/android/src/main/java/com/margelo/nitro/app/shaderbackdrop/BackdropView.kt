package com.margelo.nitro.app.shaderbackdrop

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RuntimeShader
import android.os.Build
import android.os.SystemClock
import android.view.View
import android.annotation.TargetApi
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min

/** Draws the backdrop shader. Everything the app reports is eased or decayed here, per frame. */
class BackdropView(context: Context) : View(context) {
  private val paint = Paint()
  private val shader: RuntimeShader? =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) RuntimeShader(BACKDROP_SHADER) else null

  private val startTime = SystemClock.uptimeMillis()
  private var lastFrameTime = 0f
  private var pulseLevel = 0f
  private val mood = floatArrayOf(0.25f, 0f, 0f)
  private val targetMood = floatArrayOf(0.25f, 0f, 0f)

  /** Per ripple: x, y, start time, strength. */
  private val ripples = FloatArray(RIPPLE_COUNT * 4) { if (it % 4 == 2) -100f else 0f }
  private val rippleUniforms = FloatArray(RIPPLE_COUNT * 4)
  private var nextRipple = 0

  init {
    // The image is all soft gradients: it is drawn small into a layer and scaled up.
    setLayerType(LAYER_TYPE_HARDWARE, null)
    pivotX = 0f
    pivotY = 0f
    scaleX = DOWNSCALE
    scaleY = DOWNSCALE
  }

  fun pulse(strength: Float) {
    pulseLevel = max(pulseLevel, strength)
  }

  fun ripple(x: Float, y: Float, strength: Float) {
    floatArrayOf(x, y, elapsedTime(), strength).copyInto(ripples, nextRipple * 4)
    nextRipple = (nextRipple + 1) % RIPPLE_COUNT
  }

  fun setMood(energy: Float, hue: Float, gloom: Float) {
    floatArrayOf(energy, hue, gloom).copyInto(targetMood)
    // Nothing drawn yet: start there instead of drifting to it.
    if (lastFrameTime == 0f) targetMood.copyInto(mood)
  }

  override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
    setMeasuredDimension(
      (MeasureSpec.getSize(widthMeasureSpec) / DOWNSCALE).toInt() + 1,
      (MeasureSpec.getSize(heightMeasureSpec) / DOWNSCALE).toInt() + 1,
    )
  }

  override fun onDraw(canvas: Canvas) {
    val time = elapsedTime()
    val frameTime = min(time - lastFrameTime, 0.1f)
    lastFrameTime = time
    pulseLevel *= exp(-frameTime * 7)
    val easing = 1 - exp(-frameTime * 3)
    for (index in mood.indices) {
      mood[index] += (targetMood[index] - mood[index]) * easing
    }

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU && shader != null) {
      drawShader(canvas, shader, time)
    } else {
      val hsv = floatArrayOf((mood[1] * 360 + 250) % 360, 0.7f * (1 - mood[2]), 0.15f + 0.3f * pulseLevel)
      canvas.drawColor(Color.HSVToColor(hsv))
    }
    postInvalidateOnAnimation()
  }

  @TargetApi(Build.VERSION_CODES.TIRAMISU)
  private fun drawShader(canvas: Canvas, shader: RuntimeShader, time: Float) {
    for (index in 0 until RIPPLE_COUNT) {
      val offset = index * 4
      val age = time - ripples[offset + 2]
      rippleUniforms[offset] = ripples[offset]
      rippleUniforms[offset + 1] = ripples[offset + 1]
      rippleUniforms[offset + 2] = age
      rippleUniforms[offset + 3] = if (age < RIPPLE_LIFETIME) ripples[offset + 3] else 0f
    }
    shader.setFloatUniform("frame", width.toFloat(), height.toFloat(), time, pulseLevel)
    shader.setFloatUniform("mood", mood[0], mood[1], mood[2])
    shader.setFloatUniform("ripples", rippleUniforms)
    paint.shader = shader
    canvas.drawPaint(paint)
  }

  private fun elapsedTime() = (SystemClock.uptimeMillis() - startTime) / 1000f

  private companion object {
    const val RIPPLE_COUNT = 8
    const val RIPPLE_LIFETIME = 2.5f
    const val DOWNSCALE = 3f
  }
}
