package com.swmansion.audioapi.system

import android.content.pm.PackageManager
import com.facebook.react.bridge.Promise
import com.facebook.react.modules.core.PermissionListener

class PermissionRequestListener(
  private val promise: Promise,
) : PermissionListener {
  companion object {
    const val RECORDING_REQUEST_CODE = 1234
    const val NOTIFICATION_REQUEST_CODE = 1235
    private const val PERMISSION_REQUEST_ERROR = "E_PERMISSION_REQUEST"
  }

  fun onRequestUnavailable(reason: String) = promise.reject(PERMISSION_REQUEST_ERROR, reason)

  /** For an answer known without asking, such as a permission granted at install time. */
  fun resolve(status: PermissionStatus) = promise.resolve(status.jsName)

  override fun onRequestPermissionsResult(
    requestCode: Int,
    permissions: Array<String>,
    grantResults: IntArray,
  ): Boolean {
    if (requestCode == RECORDING_REQUEST_CODE || requestCode == NOTIFICATION_REQUEST_CODE) {
      resolve(
        when (grantResults.firstOrNull()) {
          null -> PermissionStatus.UNDETERMINED
          PackageManager.PERMISSION_GRANTED -> PermissionStatus.GRANTED
          else -> PermissionStatus.DENIED
        },
      )
    }
    return true
  }
}
