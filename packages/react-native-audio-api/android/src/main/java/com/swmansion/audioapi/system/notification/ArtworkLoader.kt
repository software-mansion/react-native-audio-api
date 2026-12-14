package com.swmansion.audioapi.system.notification

import android.graphics.Bitmap
import android.net.Uri

/** Loads media notification artwork. The host supplies it to [com.swmansion.audioapi.system.AudioSystem]. */
interface ArtworkLoader {
  /** Abandons a load. Idempotent, non-blocking, and safe to call from any thread. */
  fun interface Handle {
    fun cancel()
  }

  /**
   * Fetches [uri] (`http(s)`, `file`, or `res:/<drawable id>`), decoded no smaller than
   * [targetSizePx] per side.
   *
   * [onResult] gets the bitmap, or null on failure or timeout. It is called at most once, never from
   * inside this call, on the thread the host shows notifications from. [Handle.cancel] can come too
   * late to stop it.
   */
  fun load(
    uri: Uri,
    targetSizePx: Int,
    onResult: (Bitmap?) -> Unit,
  ): Handle
}
