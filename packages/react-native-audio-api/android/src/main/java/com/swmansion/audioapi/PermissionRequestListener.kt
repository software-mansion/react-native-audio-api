package com.swmansion.audioapi

import com.facebook.react.bridge.Promise
import com.facebook.react.modules.core.PermissionListener
import com.swmansion.audioapi.system.MediaSessionManager

class PermissionRequestListener(
  private val promise: Promise,
) : PermissionListener {
  companion object {
    const val RECORDING_REQUEST_CODE = 1234
    const val NOTIFICATION_REQUEST_CODE = 1235
  }

  override fun onRequestPermissionsResult(
    requestCode: Int,
    permissions: Array<String>,
    grantResults: IntArray,
  ): Boolean {
    if (requestCode == RECORDING_REQUEST_CODE || requestCode == NOTIFICATION_REQUEST_CODE) {
      promise.resolve(MediaSessionManager.permissionRequestStatus(grantResults))
    }
    return true
  }
}
