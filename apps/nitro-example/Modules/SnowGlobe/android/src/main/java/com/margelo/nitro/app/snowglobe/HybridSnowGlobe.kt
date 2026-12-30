package com.margelo.nitro.app.snowglobe

import com.margelo.nitro.core.Callback

/** The globe is drawn on iOS only. The app offers no way to open it on Android. */
class HybridSnowGlobe : HybridSnowGlobeSpec() {
  override fun attach() = Unit

  override fun detach() = Unit

  override fun stir(strength: Double) = Unit

  override fun chime(pitch: Double, delay: Double) = Unit

  override fun sing(delay: Double) = Unit

  override fun toll(delay: Double) = Unit

  override fun setSpeed(speed: Double) = Unit

  override fun setInside(isInside: Boolean) = Unit

  override fun look(angle: Double) = Unit

  override fun setIndoors(isIndoors: Boolean) = Unit

  override fun turnHead(angle: Double) = Unit

  override fun shakeRoof() = doubleArrayOf()

  override fun launch(delay: Double, place: SkyPlace?) = Burst(0.0, 1.0, 0.0)

  override fun framesPerSecond() = 0.0

  override fun touchedPart() = VillagePart.SNOW

  override fun setOnShake(listener: Callback<(strength: Double) -> Unit>?) = Unit

  companion object : HybridSnowGlobeSpec.Companion {
    override fun constructor() = HybridSnowGlobe()
  }
}
