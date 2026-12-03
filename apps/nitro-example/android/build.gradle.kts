plugins {
  id("com.android.application") version "8.13.2" apply false
  id("com.android.library") version "8.13.2" apply false
  id("org.jetbrains.kotlin.android") version "2.2.0" apply false
}

// Release builds run lint, which crashes on nitro-audio-api's Kotlin ("this is a bug in lint",
// AudioEvent.kt) because this repository symlinks it. The published package lints fine.
subprojects {
    tasks.matching { it.name.startsWith("lintVital") }.configureEach { enabled = false }
}
