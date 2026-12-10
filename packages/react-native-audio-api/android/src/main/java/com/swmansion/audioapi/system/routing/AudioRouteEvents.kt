package com.swmansion.audioapi.system.routing

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.SystemSubscription
import java.util.concurrent.Executor

/**
 * A subscription to the system's audio route events: one per runtime's
 * [com.swmansion.audioapi.system.AudioSystem] and one in [AudioRouting]. Every callback arrives
 * on the handler's thread (the main thread) and only reports what changed; [Listener] decides
 * which components act on it.
 */
class AudioRouteEvents(
  private val audioManager: AudioManager,
  private val context: Context,
  private val handler: Handler,
  private val listener: Listener,
) : SystemSubscription {
  interface Listener {
    fun onDevicesAdded(devices: Array<out AudioDeviceInfo>)

    fun onDevicesRemoved(devices: Array<out AudioDeviceInfo>)

    /** Android 12+ only: the device the platform routes communication to, null when cleared. */
    fun onCommunicationDeviceChanged(device: AudioDeviceInfo?)

    /**
     * Below Android 12 only: the Bluetooth SCO audio link came up ([connected]) or went down.
     * 12+ reports the link through [onCommunicationDeviceChanged] instead.
     */
    fun onScoAudioStateChanged(connected: Boolean)
  }

  /** Each registration replays every connected device as added; that snapshot is not a change. */
  private var receivedInitialDevices = false

  private val deviceCallback =
    object : AudioDeviceCallback() {
      override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
        if (!receivedInitialDevices) {
          receivedInitialDevices = true
          return
        }
        listener.onDevicesAdded(addedDevices)
      }

      override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
        listener.onDevicesRemoved(removedDevices)
      }
    }

  /** Android 12+ only. */
  private var communicationDeviceListener: AudioManager.OnCommunicationDeviceChangedListener? = null

  private val scoStateReceiver =
    object : BroadcastReceiver() {
      @Suppress("DEPRECATION")
      override fun onReceive(
        context: Context,
        intent: Intent,
      ) {
        // Registering for a sticky broadcast replays the last one; that is not a change.
        if (isInitialStickyBroadcast) {
          return
        }
        when (intent.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, AudioManager.SCO_AUDIO_STATE_ERROR)) {
          AudioManager.SCO_AUDIO_STATE_CONNECTED -> listener.onScoAudioStateChanged(connected = true)
          AudioManager.SCO_AUDIO_STATE_DISCONNECTED -> listener.onScoAudioStateChanged(connected = false)
        }
      }
    }

  /** Below Android 12 only. */
  private val scoStateSubscription =
    // A system broadcast, so the receiver has to be exported.
    @Suppress("DEPRECATION")
    BroadcastSubscription(
      context,
      scoStateReceiver,
      IntentFilter(AudioManager.ACTION_SCO_AUDIO_STATE_UPDATED),
      exported = true,
      handler,
    )

  private var registered = false

  override fun register() {
    if (registered) {
      return
    }

    registered = true
    receivedInitialDevices = false
    audioManager.registerAudioDeviceCallback(deviceCallback, handler)

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      val communicationListener = AudioManager.OnCommunicationDeviceChangedListener(listener::onCommunicationDeviceChanged)
      audioManager.addOnCommunicationDeviceChangedListener(Executor(handler::post), communicationListener)
      communicationDeviceListener = communicationListener
    } else {
      scoStateSubscription.register()
    }
  }

  override fun unregister() {
    if (!registered) {
      return
    }

    registered = false
    audioManager.unregisterAudioDeviceCallback(deviceCallback)

    communicationDeviceListener?.let {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        audioManager.removeOnCommunicationDeviceChangedListener(it)
      }
    }
    communicationDeviceListener = null

    scoStateSubscription.unregister()
  }
}
