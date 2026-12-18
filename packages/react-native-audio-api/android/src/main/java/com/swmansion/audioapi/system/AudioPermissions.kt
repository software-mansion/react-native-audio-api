package com.swmansion.audioapi.system

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.activity.ComponentActivity
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.app.ActivityCompat
import com.swmansion.audioapi.BuildConfig
import java.util.concurrent.atomic.AtomicInteger

/**
 * Requests and checks the recording and notification permissions, with the statuses JS expects.
 * Every failure is an [AudioAPIError].
 */
class AudioPermissions(
  private val context: Context,
  private val currentActivity: () -> Activity?,
) {
  private companion object {
    const val REQUEST_KEY_PREFIX = "react-native-audio-api:permission:"
    val requestCount = AtomicInteger()
  }

  /**
   * [onResult] gets the user's answer ([PermissionStatus.UNDETERMINED] when the dialog was
   * dismissed without one), or why the dialog could not be shown. It is never called when the
   * activity is recreated while the dialog is up.
   */
  fun requestRecording(onResult: (Result<PermissionStatus>) -> Unit) {
    if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      onResult(Result.failure(AudioAPIError.recordingDisabled()))
    } else {
      request(Manifest.permission.RECORD_AUDIO, onResult)
    }
  }

  /** Throws when the library was built without the recorder. */
  fun checkRecording(): PermissionStatus =
    if (BuildConfig.RN_AUDIO_API_AUDIO_RECORDER_DISABLED) {
      throw AudioAPIError.recordingDisabled()
    } else {
      permissionStatus(Manifest.permission.RECORD_AUDIO)
    }

  /** Same contract as [requestRecording]. */
  fun requestNotifications(onResult: (Result<PermissionStatus>) -> Unit) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      request(Manifest.permission.POST_NOTIFICATIONS, onResult)
    } else {
      // Granted at install time before Android 13.
      onResult(Result.success(PermissionStatus.GRANTED))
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
    onResult: (Result<PermissionStatus>) -> Unit,
  ) {
    // No activity while the app is in the background or before it has one; the dialog needs one.
    val activity = currentActivity() as? ComponentActivity
    if (activity == null) {
      val reason = IllegalStateException("Cannot request $permission: no foreground activity")
      onResult(Result.failure(AudioAPIError.permissionRequestFailed(reason)))
      return
    }

    activity.runOnUiThread {
      try {
        lateinit var launcher: ActivityResultLauncher<Array<String>>
        // Not `RequestPermission`: it reports a dismissed dialog as not granted, where this one
        // leaves the permission out of its result.
        launcher =
          activity.activityResultRegistry.register(
            REQUEST_KEY_PREFIX + requestCount.incrementAndGet(),
            ActivityResultContracts.RequestMultiplePermissions(),
          ) { results ->
            launcher.unregister()
            val status =
              when (results[permission]) {
                null -> PermissionStatus.UNDETERMINED
                true -> PermissionStatus.GRANTED
                false -> PermissionStatus.DENIED
              }
            onResult(Result.success(status))
          }
        launcher.launch(arrayOf(permission))
      } catch (exception: RuntimeException) {
        onResult(Result.failure(AudioAPIError.permissionRequestFailed(exception)))
      }
    }
  }

  /** The caller decides from it whether to request; see [PermissionStatus]. */
  private fun permissionStatus(permission: String): PermissionStatus {
    val activity = currentActivity()

    return when {
      context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED -> PermissionStatus.GRANTED
      activity != null && ActivityCompat.shouldShowRequestPermissionRationale(activity, permission) -> PermissionStatus.DENIED
      else -> PermissionStatus.UNDETERMINED
    }
  }
}
