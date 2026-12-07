package com.swmansion.audioapi.system

/** Mirrors `PermissionStatus` in `src/system/types.ts`. */
enum class PermissionStatus(
  val jsName: String,
) {
  GRANTED("Granted"),

  /** Refused, and the app may still ask again. */
  DENIED("Denied"),

  /** Never asked, or refused with "Don't ask again", matching iOS. */
  UNDETERMINED("Undetermined"),
}
