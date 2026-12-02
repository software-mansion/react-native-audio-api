package com.margelo.nitro.nitroaudioapi

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log
import com.swmansion.audioapi.system.notification.ArtworkLoader
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Loads notification artwork without an image pipeline: NitroUI has no Fresco. Fetches and decodes
 * on a worker thread and delivers on the caller's thread, as [ArtworkLoader] requires.
 */
class BitmapArtworkLoader(
  private val context: Context,
) : ArtworkLoader {
  companion object {
    private const val TAG = "BitmapArtworkLoader"
    private const val TIMEOUT_MS = 10_000
  }

  private val executor = Executors.newSingleThreadExecutor()

  override fun load(
    uri: Uri,
    targetSizePx: Int,
    onResult: (Bitmap?) -> Unit,
  ): ArtworkLoader.Handle {
    val caller = Handler(Looper.myLooper() ?: Looper.getMainLooper())
    val isCancelled = AtomicBoolean(false)
    executor.execute {
      val bitmap =
        runCatching { decode(uri, targetSizePx) }
          .onFailure { Log.w(TAG, "Failed to load artwork from $uri: ${it.message}") }
          .getOrNull()
      caller.post {
        // Cancelled loads stay silent, so a stale artwork never replaces the current one.
        if (!isCancelled.get()) onResult(bitmap)
      }
    }
    return ArtworkLoader.Handle { isCancelled.set(true) }
  }

  /** Decoded no smaller than [targetSizePx] per side, downsampled by powers of two. */
  private fun decode(
    uri: Uri,
    targetSizePx: Int,
  ): Bitmap? {
    val bytes = open(uri).use { it.readBytes() }
    val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
    var sampleSize = 1
    while (bounds.outWidth / (sampleSize * 2) >= targetSizePx && bounds.outHeight / (sampleSize * 2) >= targetSizePx) {
      sampleSize *= 2
    }
    return BitmapFactory.decodeByteArray(bytes, 0, bytes.size, BitmapFactory.Options().apply { inSampleSize = sampleSize })
  }

  private fun open(uri: Uri): InputStream =
    when (uri.scheme) {
      "http", "https" -> {
        val connection = URL(uri.toString()).openConnection() as HttpURLConnection
        connection.connectTimeout = TIMEOUT_MS
        connection.readTimeout = TIMEOUT_MS
        connection.inputStream
      }

      // A bundled drawable, as PlaybackNotification names it: res:/<id>.
      "res" -> context.resources.openRawResource(uri.path!!.trimStart('/').toInt())

      else -> context.contentResolver.openInputStream(uri) ?: error("Cannot open $uri")
    }
}
