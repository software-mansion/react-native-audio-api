package com.swmansion.audioapi.system

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.ActivityCompat
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.modules.core.PermissionAwareActivity
import com.facebook.react.modules.core.PermissionListener
import java.lang.ref.WeakReference

/** Requests and checks the recording and notification permissions, with the statuses JS expects. */
class AudioPermissions(
  private val reactContext: WeakReference<ReactApplicationContext>,
) {
  fun requestRecording(listener: PermissionListener) =
    request(Manifest.permission.RECORD_AUDIO, PermissionRequestListener.RECORDING_REQUEST_CODE, listener)

  fun checkRecording(): String = permissionStatus(Manifest.permission.RECORD_AUDIO)

  fun requestNotifications(listener: PermissionListener) {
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

  fun checkNotifications(): String =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      permissionStatus(Manifest.permission.POST_NOTIFICATIONS)
    } else {
      // Granted at install time before Android 13.
      "Granted"
    }

  private fun request(
    permission: String,
    requestCode: Int,
    listener: PermissionListener,
  ) {
    val activity = reactContext.get()!!.currentActivity as PermissionAwareActivity
    activity.requestPermissions(arrayOf(permission), requestCode, listener)
  }

  /**
   * "Denied" when the user refused and may still be asked again; "Undetermined" when never asked
   * or after "Don't ask again", matching iOS, so the caller decides whether to request.
   */
  private fun permissionStatus(permission: String): String {
    val context = reactContext.get()!!
    val activity = context.currentActivity

    return when {
      context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED -> "Granted"
      activity != null && ActivityCompat.shouldShowRequestPermissionRationale(activity, permission) -> "Denied"
      else -> "Undetermined"
    }
  }
}
