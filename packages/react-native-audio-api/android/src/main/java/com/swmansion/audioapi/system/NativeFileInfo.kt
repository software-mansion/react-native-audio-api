package com.swmansion.audioapi.system

import android.content.Context

object NativeFileInfo {
  /** The application context, which lives as long as the process. */
  private lateinit var context: Context

  fun initialize(context: Context) {
    this.context = context.applicationContext
  }

  @JvmStatic
  fun getFilesDir(): String = context.filesDir.absolutePath

  @JvmStatic
  fun getCacheDir(): String = context.cacheDir.absolutePath
}
