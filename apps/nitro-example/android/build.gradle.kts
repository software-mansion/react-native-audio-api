plugins {
  id("com.android.application") version "8.13.2" apply false
  id("com.android.library") version "8.13.2" apply false
  id("org.jetbrains.kotlin.android") version "2.2.0" apply false
}

// Lint crashes on Kotlin files reached through links, which is how this repository shares
// react-native-audio-api's sources with nitro-audio-api. The published package has real files.
subprojects {
  tasks.configureEach {
    if (name.startsWith("lintVital")) enabled = false
  }
}
