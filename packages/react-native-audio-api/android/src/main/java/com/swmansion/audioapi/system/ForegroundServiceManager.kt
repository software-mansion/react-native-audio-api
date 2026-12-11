package com.swmansion.audioapi.system

import android.content.Context
import android.content.Intent
import android.util.Log
import androidx.core.content.ContextCompat
import com.swmansion.audioapi.LogTag
import com.swmansion.audioapi.system.notification.BaseNotification

/**
 * Centralized manager for foreground service lifecycle.
 * Handles starting/stopping foreground service based on active subscribers.
 *
 * Subscribe and unsubscribe run on the caller's thread (the JS thread, or the recording
 * notification receiver's executor), while the service's own callbacks run on the main
 * thread. The manager therefore tracks what it asked for ([startIntentSent]) separately
 * from what the service reports ([isServiceRunning]), and never infers one from the other.
 */
object ForegroundServiceManager {
  private const val TAG = LogTag.PREFIX + "ForegroundServiceManager"

  /** The application context, which lives as long as the process. */
  private lateinit var context: Context
  private val subscribers = mutableSetOf<BaseNotification>()
  private var isServiceRunning = false
  private var startIntentSent = false

  /** Set while a restart triggered by [onServiceDestroyed] is in flight, so a service that
   * never comes up cannot be restarted in a loop. */
  private var restartAfterDestroyPending = false

  fun initialize(context: Context) {
    this.context = context.applicationContext
  }

  /** Starts the service for a notification that starts showing. */
  @Synchronized
  fun subscribe(subscriber: BaseNotification) {
    if (subscribers.add(subscriber)) {
      startForegroundService()
    }
  }

  /** Stops the service once no shown notification needs it. */
  @Synchronized
  fun unsubscribe(subscriber: BaseNotification) {
    if (subscribers.remove(subscriber)) {
      stopServiceIfNotNeeded()
    }
  }

  /**
   * Called from [CentralizedForegroundService.onCreate].
   */
  @Synchronized
  internal fun onServiceCreated() {
    isServiceRunning = true
    restartAfterDestroyPending = false
  }

  @Synchronized
  internal fun onServiceDestroyed() {
    isServiceRunning = false

    val stillWanted = startIntentSent && subscribers.isNotEmpty() && !restartAfterDestroyPending
    // The instance is gone, so the previous request is spent either way: anything that
    // needs the service from here on has to ask for it again.
    startIntentSent = false

    if (!stillWanted) {
      return
    }

    Log.w(TAG, "Service destroyed while ${subscribers.size} subscriber(s) still need it, restarting")
    restartAfterDestroyPending = true
    startForegroundService()
  }

  private fun stopServiceIfNotNeeded() {
    if ((startIntentSent || isServiceRunning) && subscribers.isEmpty()) {
      stopForegroundService()
    }
  }

  private fun startForegroundService() {
    try {
      ContextCompat.startForegroundService(context, serviceIntent(CentralizedForegroundService.ACTION_START))
      startIntentSent = true
    } catch (e: Exception) {
      Log.e(TAG, "Error starting foreground service: ${e.message}", e)
    }
  }

  private fun stopForegroundService() {
    startIntentSent = false

    try {
      context.startService(serviceIntent(CentralizedForegroundService.ACTION_STOP))
    } catch (e: Exception) {
      Log.e(TAG, "Error stopping foreground service: ${e.message}", e)
    }
  }

  private fun serviceIntent(action: String) = Intent(context, CentralizedForegroundService::class.java).setAction(action)

  @Synchronized
  fun cleanup() {
    subscribers.clear()
    stopServiceIfNotNeeded()
  }
}
