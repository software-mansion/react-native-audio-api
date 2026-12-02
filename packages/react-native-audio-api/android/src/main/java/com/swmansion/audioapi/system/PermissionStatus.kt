package com.swmansion.audioapi.system

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.ActivityCompat

/** Mirrors `PermissionStatus` in `src/system/types.ts`. */
enum class PermissionStatus(
  val jsName: String,
) {
  GRANTED("Granted"),

  /** Refused, and the app may still ask again. */
  DENIED("Denied"),

  /** Never asked, or refused with "Don't ask again", matching iOS. */
  UNDETERMINED("Undetermined"),
  ;

  /**
   * The checks every host shares; requesting needs the host's activity and result callback, so each
   * host requests on its own. [activity] is the host's current one, if any: without it a refusal
   * reads as [UNDETERMINED].
   */
  companion object {
    fun ofRecording(
      context: Context,
      activity: Activity?,
    ): PermissionStatus = of(context, activity, Manifest.permission.RECORD_AUDIO)

    fun ofNotifications(
      context: Context,
      activity: Activity?,
    ): PermissionStatus =
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
        of(context, activity, Manifest.permission.POST_NOTIFICATIONS)
      } else {
        // Granted at install time before Android 13.
        GRANTED
      }

    /** The caller decides from it whether to request. */
    private fun of(
      context: Context,
      activity: Activity?,
      permission: String,
    ): PermissionStatus =
      when {
        context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED -> GRANTED
        activity != null && ActivityCompat.shouldShowRequestPermissionRationale(activity, permission) -> DENIED
        else -> UNDETERMINED
      }
  }
}
