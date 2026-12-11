package com.swmansion.audioapi.system.notification

import android.content.Context

/** An image option's source: a URI or resource name, or a bundled JS image's `{ uri }`. */
internal fun imageSource(option: Any?): String? = (if (option is Map<*, *>) option["uri"] else option) as String?

/**
 * The drawable a JS option names: a numeric id or a resource name (release builds bundle JS images
 * as drawables, named in lowercase with underscores). Null when the app has none by that name.
 */
internal fun Context.drawableResourceId(name: String): Int? {
  val normalized = if (':' in name) name else name.lowercase().replace("-", "_")
  val id = normalized.toIntOrNull() ?: resources.getIdentifier(normalized, "drawable", packageName)
  return id.takeIf { it != 0 }
}
