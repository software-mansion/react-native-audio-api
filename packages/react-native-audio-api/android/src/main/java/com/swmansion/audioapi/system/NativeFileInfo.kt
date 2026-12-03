package com.swmansion.audioapi.system

import android.content.Context

object NativeFileInfo {
  private lateinit var context: Context

  /** @param context Any context of the app; keeps its application context. */
  fun initialize(context: Context) {
    this.context = context.applicationContext
  }

  @JvmStatic
  fun getFilesDir(): String = context.filesDir.absolutePath

  @JvmStatic
  fun getCacheDir(): String = context.cacheDir.absolutePath
}
