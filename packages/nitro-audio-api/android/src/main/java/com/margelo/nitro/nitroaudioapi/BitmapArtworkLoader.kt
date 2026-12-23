package com.margelo.nitro.nitroaudioapi

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Matrix
import android.media.ExifInterface
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.util.LruCache
import android.util.TypedValue
import androidx.core.graphics.drawable.toBitmap
import com.swmansion.audioapi.system.notification.ArtworkLoader
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.net.URL
import java.util.concurrent.CancellationException
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.roundToInt

/** Loads artwork with the platform's own decoder: NitroUI has no image pipeline for modules to share. */
class BitmapArtworkLoader(
  private val context: Context,
) : ArtworkLoader {
  private companion object {
    const val TAG = "BitmapArtworkLoader"

    /** Deadline covering connect, download and decode together. */
    const val TIMEOUT_MS = 10_000

    /** Holds the last few covers, each up to about 4 MB when square. */
    const val CACHE_SIZE_BYTES = 16 * 1024 * 1024

    /** The whole encoded body is held before decoding, so a huge or bogus response is cut off here. */
    const val MAX_ENCODED_BYTES = 16 * 1024 * 1024

    /** A thread per load, so an abandoned one that is still stuck on the network holds up no other. */
    val executor = Executors.newCachedThreadPool()
  }

  /** The thread NitroUI runs JavaScript on, so the one that shows notifications. */
  private val mainHandler = Handler(Looper.getMainLooper())

  /** Saves downloading a cover again when the user goes back to an earlier track. */
  private val cache =
    object : LruCache<Uri, Bitmap>(CACHE_SIZE_BYTES) {
      override fun sizeOf(
        uri: Uri,
        bitmap: Bitmap,
      ) = bitmap.allocationByteCount
    }

  override fun load(
    uri: Uri,
    targetSizePx: Int,
    onResult: (Bitmap?) -> Unit,
  ): ArtworkLoader.Handle {
    val isDone = AtomicBoolean(false)
    val onTimeout =
      Runnable {
        if (isDone.compareAndSet(false, true)) {
          Log.w(TAG, "Loading artwork from $uri took over $TIMEOUT_MS ms")
          onResult(null)
        }
      }
    mainHandler.postDelayed(onTimeout, TIMEOUT_MS.toLong())
    executor.execute {
      val bitmap =
        runCatching { cache[uri] ?: read(uri, targetSizePx, isDone).also { cache.put(uri, it) } }
          .onFailure { if (!isDone.get()) Log.w(TAG, "Failed to load artwork from $uri", it) }
          .getOrNull()
      mainHandler.post {
        mainHandler.removeCallbacks(onTimeout)
        if (isDone.compareAndSet(false, true)) onResult(bitmap)
      }
    }
    return ArtworkLoader.Handle { isDone.set(true) }
  }

  private fun read(
    uri: Uri,
    targetSizePx: Int,
    isDone: AtomicBoolean,
  ): Bitmap {
    if (uri.scheme == "res" && isXml(uri.drawableId)) return draw(uri.drawableId, targetSizePx)
    return decode(open(uri).use { it.readUntil(isDone) }, targetSizePx)
  }

  private val Uri.drawableId get() = checkNotNull(lastPathSegment).toInt()

  /** Whether the drawable is a vector or a shape, which has no encoded image to decode. */
  private fun isXml(drawableId: Int): Boolean {
    val value = TypedValue()
    context.resources.getValue(drawableId, value, true)
    return value.string.endsWith(".xml")
  }

  private fun draw(
    drawableId: Int,
    targetSizePx: Int,
  ): Bitmap {
    val drawable = checkNotNull(context.getDrawable(drawableId))
    val shortSide = minOf(drawable.intrinsicWidth, drawable.intrinsicHeight)
    check(shortSide > 0) { "The drawable has no size of its own" }
    val scale = targetSizePx.toFloat() / shortSide
    return drawable.toBitmap((drawable.intrinsicWidth * scale).roundToInt(), (drawable.intrinsicHeight * scale).roundToInt())
  }

  /** Stops early once [isDone], as a read that keeps getting data never times out. */
  private fun InputStream.readUntil(isDone: AtomicBoolean): ByteArray {
    val bytes = ByteArrayOutputStream()
    val buffer = ByteArray(DEFAULT_BUFFER_SIZE)
    while (true) {
      val count = read(buffer)
      if (count < 0) return bytes.toByteArray()
      if (isDone.get()) throw CancellationException()
      check(bytes.size() + count <= MAX_ENCODED_BYTES) { "Artwork is over $MAX_ENCODED_BYTES bytes" }
      bytes.write(buffer, 0, count)
    }
  }

  private fun decode(
    bytes: ByteArray,
    targetSizePx: Int,
  ): Bitmap {
    val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
    options.inJustDecodeBounds = false
    options.inSampleSize = (minOf(options.outWidth, options.outHeight) / targetSizePx).coerceAtLeast(1).takeHighestOneBit()
    val bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options) ?: error("Not an image Android can decode")
    return if (options.outMimeType == "image/jpeg") bitmap.rotatedBy(exifRotation(bytes)) else bitmap
  }

  /** The clockwise turn that puts a photo upright. [BitmapFactory] applies it to HEIF, but not to JPEG. */
  private fun exifRotation(bytes: ByteArray): Float {
    val orientation =
      runCatching { ExifInterface(ByteArrayInputStream(bytes)).getAttributeInt(ExifInterface.TAG_ORIENTATION, 0) }.getOrDefault(0)
    return when (orientation) {
      ExifInterface.ORIENTATION_ROTATE_90 -> 90f
      ExifInterface.ORIENTATION_ROTATE_180 -> 180f
      ExifInterface.ORIENTATION_ROTATE_270 -> 270f
      else -> 0f
    }
  }

  private fun Bitmap.rotatedBy(degrees: Float): Bitmap =
    if (degrees == 0f) this else Bitmap.createBitmap(this, 0, 0, width, height, Matrix().apply { setRotate(degrees) }, true)

  private fun open(uri: Uri): InputStream =
    when (uri.scheme) {
      "http", "https" ->
        URL(uri.toString())
          .openConnection()
          .apply {
            connectTimeout = TIMEOUT_MS
            readTimeout = TIMEOUT_MS
          }.getInputStream()
      "res" -> context.resources.openRawResource(uri.drawableId)
      else -> context.contentResolver.openInputStream(uri) ?: error("Nothing to read at $uri")
    }
}
