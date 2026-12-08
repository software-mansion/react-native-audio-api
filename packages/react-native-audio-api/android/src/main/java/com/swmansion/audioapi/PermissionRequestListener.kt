package com.swmansion.audioapi

import android.content.pm.PackageManager
import com.facebook.react.bridge.Promise
import com.facebook.react.modules.core.PermissionListener
import com.swmansion.audioapi.system.PermissionStatus

class PermissionRequestListener(
  private val promise: Promise,
) : PermissionListener {
  companion object {
    const val RECORDING_REQUEST_CODE = 1234
    const val NOTIFICATION_REQUEST_CODE = 1235
    private const val PERMISSION_REQUEST_ERROR = "E_PERMISSION_REQUEST"
  }

  fun onRequestUnavailable(reason: String) = promise.reject(PERMISSION_REQUEST_ERROR, reason)

  override fun onRequestPermissionsResult(
    requestCode: Int,
    permissions: Array<String>,
    grantResults: IntArray,
  ): Boolean {
    if (requestCode == RECORDING_REQUEST_CODE || requestCode == NOTIFICATION_REQUEST_CODE) {
      val status =
        when {
          grantResults.isEmpty() -> PermissionStatus.UNDETERMINED
          grantResults[0] == PackageManager.PERMISSION_GRANTED -> PermissionStatus.GRANTED
          else -> PermissionStatus.DENIED
        }
      promise.resolve(status.jsName)
    }
    return true
  }
}
