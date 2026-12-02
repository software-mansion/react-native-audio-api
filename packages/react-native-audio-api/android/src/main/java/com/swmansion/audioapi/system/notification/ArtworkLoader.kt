package com.swmansion.audioapi.system.notification

import android.graphics.Bitmap
import android.net.Uri

/**
 * Loads media notification artwork. Supplied by the host: React Native's is
 * `FrescoArtworkLoader`, which shares the app's image pipeline and caches.
 */
fun interface ArtworkLoader {
  /** Abandons a load. Idempotent, non-blocking, and safe to call from any thread. */
  fun interface Handle {
    fun cancel()
  }

  /**
   * Fetches [uri], decoded no smaller than [targetSizePx] per side. [uri] is a URL, a file, or a
   * bundled drawable as `res:/<id>`. [onResult] runs on the thread the notification methods are
   * called on, with null on failure.
   */
  fun load(
    uri: Uri,
    targetSizePx: Int,
    onResult: (Bitmap?) -> Unit,
  ): Handle
}
