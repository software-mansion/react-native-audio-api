package com.swmansion.audioapi

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.ActivityCompat
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.modules.core.PermissionAwareActivity
import com.swmansion.audioapi.system.PermissionStatus
import java.lang.ref.WeakReference

/** Requests and checks the recording and notification permissions, with the statuses JS expects. */
class AudioPermissions(
  private val reactContext: WeakReference<ReactApplicationContext>,
) {
  /** [listener] gets the user's answer, or why the dialog could not be shown. */
  fun requestRecording(listener: PermissionRequestListener) =
    request(Manifest.permission.RECORD_AUDIO, PermissionRequestListener.RECORDING_REQUEST_CODE, listener)

  fun checkRecording(): PermissionStatus = permissionStatus(Manifest.permission.RECORD_AUDIO)

  /** Same contract as [requestRecording]. */
  fun requestNotifications(listener: PermissionRequestListener) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      request(Manifest.permission.POST_NOTIFICATIONS, PermissionRequestListener.NOTIFICATION_REQUEST_CODE, listener)
    } else {
      // Granted at install time before Android 13.
      listener.onRequestPermissionsResult(
        PermissionRequestListener.NOTIFICATION_REQUEST_CODE,
        arrayOf(Manifest.permission.POST_NOTIFICATIONS),
        intArrayOf(PackageManager.PERMISSION_GRANTED),
      )
    }
  }

  fun checkNotifications(): PermissionStatus =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      permissionStatus(Manifest.permission.POST_NOTIFICATIONS)
    } else {
      // Granted at install time before Android 13.
      PermissionStatus.GRANTED
    }

  private fun request(
    permission: String,
    requestCode: Int,
    listener: PermissionRequestListener,
  ) {
    // No activity while the app is in the background or before it has one; the dialog needs one.
    val activity = reactContext.get()?.currentActivity as? PermissionAwareActivity
    if (activity == null) {
      listener.onRequestUnavailable("Cannot request $permission: no foreground activity")
      return
    }
    activity.requestPermissions(arrayOf(permission), requestCode, listener)
  }

  /** The caller decides from it whether to request; see [PermissionStatus]. */
  private fun permissionStatus(permission: String): PermissionStatus {
    val context = reactContext.get() ?: return PermissionStatus.UNDETERMINED
    val activity = context.currentActivity

    return when {
      context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED -> PermissionStatus.GRANTED
      activity != null && ActivityCompat.shouldShowRequestPermissionRationale(activity, permission) -> PermissionStatus.DENIED
      else -> PermissionStatus.UNDETERMINED
    }
  }
}
