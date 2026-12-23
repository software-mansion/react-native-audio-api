package com.swmansion.audioapi

import com.margelo.nitroui.runtime.R as RuntimeR

// React Native builds the library as an Android module of its own, with its own generated classes.
// Here it is compiled into NitroUI's, so the two the shared sources use stand for NitroUI's, which
// `nitro-ui.gradle` adds the fields and drawables to.

typealias BuildConfig = com.margelo.nitroui.runtime.BuildConfig

/** A property, because the Android Gradle plugin drops every class named `R` from a library. */
@Suppress("ktlint:standard:property-naming")
internal val R = Resources

internal object Resources {
  val drawable = Drawables
}

@Suppress("ktlint:standard:property-naming")
internal object Drawables {
  val stop = RuntimeR.drawable.stop
  val skip_forward = RuntimeR.drawable.skip_forward
  val skip_forward_15 = RuntimeR.drawable.skip_forward_15
  val skip_backward = RuntimeR.drawable.skip_backward
  val skip_backward_15 = RuntimeR.drawable.skip_backward_15
}
