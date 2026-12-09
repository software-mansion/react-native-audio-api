package com.swmansion.audioapi.system

/** Mirrors `PermissionStatus` in `src/system/types.ts`. */
enum class PermissionStatus(
  val jsName: String,
) {
  /** Never asked, or refused with "Don't ask again", matching iOS. */
  UNDETERMINED("Undetermined"),

  /** Refused, and the app may still ask again. */
  DENIED("Denied"),

  GRANTED("Granted"),
}
