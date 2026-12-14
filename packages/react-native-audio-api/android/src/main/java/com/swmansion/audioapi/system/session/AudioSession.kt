package com.swmansion.audioapi.system.session

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Handler
import android.os.Looper
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.SystemSubscription
import java.lang.ref.WeakReference

/**
 * The app's audio session on Android: audio focus and interruptions, the voice-communication
 * session, the system volume, and the recorder being silenced by the system. Focus, the
 * communication session and recording-silence observation are confined to the main thread; every
 * method here may be called from any thread.
 */
class AudioSession(
  private val audioManager: AudioManager,
  emitter: AudioEventEmitter,
  private val mainHandler: Handler,
  context: Context,
  communicationRoute: CommunicationRoute,
) {
  private val recordingSilence = RecordingSilenceListener(audioManager, emitter, mainHandler)

  /** Registered by `AudioSystem` for the module's lifetime. */
  val subscriptions: List<SystemSubscription> = listOf(recordingSilence)

  /** Registered on demand from JS. */
  private val focusListener: AudioFocusListener =
    AudioFocusListener(WeakReference(audioManager), emitter, mainHandler) {
      communicationSession.isActive
    }
  private val communicationSession: CommunicationSession =
    CommunicationSession(audioManager, focusListener, communicationRoute, emitter::emitRouteChange)

  /** Sends JS `volumeChange` on every system volume change, while JS observes it; see [observeVolumeChanges]. */
  private val volumeChanges: SystemSubscription =
    BroadcastSubscription(
      context,
      object : BroadcastReceiver() {
        override fun onReceive(
          context: Context?,
          intent: Intent?,
        ) = emitter.emit(AudioEvent.VOLUME_CHANGE, mapOf("value" to systemVolume()))
      },
      // Not in the public SDK, but every Android version sends it.
      IntentFilter("android.media.VOLUME_CHANGED_ACTION"),
      exported = false,
    )

  fun setSystemOptions(
    mode: AndroidAudioMode?,
    communicationDevice: Result<CommunicationDevice>?,
  ) = runOnMain {
    communicationSession.configure(mode, communicationDevice)
  }

  fun setActivity(
    enabled: Boolean,
    onComplete: (String?) -> Unit,
  ) = runOnMain {
    if (enabled) {
      onComplete(communicationSession.activate())
    } else {
      communicationSession.deactivate()
      onComplete(null)
    }
  }

  /** Ignored while a communication session holds its own focus. */
  fun observeInterruptions(
    focus: AudioFocusType,
    enabled: Boolean,
  ) = runOnMain {
    if (communicationSession.isActive) {
      return@runOnMain
    }
    if (enabled) {
      focusListener.requestAudioFocus(focus.focusGain)
    } else {
      focusListener.abandonAudioFocus()
    }
  }

  fun setCommunicationDevice(
    device: CommunicationDevice,
    onComplete: (String?) -> Unit,
  ) = runOnMain {
    onComplete(communicationSession.requestDevice(device))
  }

  fun getCommunicationDevice(onComplete: (AudioDeviceInfo?) -> Unit) =
    runOnMain {
      onComplete(communicationSession.currentDevice())
    }

  /** Called on the main thread when the platform's communication device changes. */
  fun onCommunicationDeviceChanged() = communicationSession.onCommunicationDeviceChanged()

  fun observeVolumeChanges(observe: Boolean) {
    if (observe) {
      volumeChanges.register()
    } else {
      volumeChanges.unregister()
    }
  }

  /**
   * Emits `interruption` when the system silences the recorder and when it lets go, without
   * requesting audio focus. API 29+. The silenced audio is dropped either way.
   */
  fun observeRecordingInterruptions(enabled: Boolean) = runOnMain { recordingSilence.isEmitting = enabled }

  /** Whether the system silences the recorder now; read synchronously, observation not needed. API 29+. */
  fun isRecordingSilenced(): Boolean = recordingSilence.isRecordingSilenced()

  /** STREAM_MUSIC volume as a 0..1 fraction of its maximum, the scale of the volumeChange event. */
  fun systemVolume(): Double {
    val current = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC).toDouble()
    val max = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).toDouble()
    return if (max > 0) current / max else 0.0
  }

  fun preferredSampleRate(): Double = audioManager.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE).toDouble()

  /** Ends the communication session, gives up focus and stops observing volume and emitting recording interruptions. */
  fun release() {
    runOnMain {
      recordingSilence.isEmitting = false
      communicationSession.deactivate()
      focusListener.abandonAudioFocus()
    }
    volumeChanges.unregister()
  }

  private fun runOnMain(action: () -> Unit) {
    if (Looper.myLooper() == mainHandler.looper) {
      action()
    } else {
      mainHandler.post(action)
    }
  }
}
