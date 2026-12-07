package com.swmansion.audioapi.system.session

import android.content.Context
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.annotation.RequiresApi
import com.facebook.react.bridge.ReadableMap
import com.swmansion.audioapi.system.AudioDeviceDescriptions
import com.swmansion.audioapi.system.AudioEventEmitter
import com.swmansion.audioapi.system.BroadcastSubscription
import com.swmansion.audioapi.system.CommunicationRoute
import com.swmansion.audioapi.system.SystemSubscription
import java.lang.ref.WeakReference

/**
 * The app's audio session on Android: audio focus and interruptions, the voice-communication
 * session, and the system volume. Focus and the communication session are confined to the main
 * thread; every method here may be called from any thread.
 */
class AudioSession(
  private val audioManager: AudioManager,
  emitter: AudioEventEmitter,
  private val mainHandler: Handler,
  context: Context,
  communicationRoute: CommunicationRoute,
) {
  private val focusListener: AudioFocusListener =
    AudioFocusListener(WeakReference(audioManager), emitter, mainHandler) {
      communicationSession.isActive
    }
  private val communicationSession: CommunicationSession =
    CommunicationSession(audioManager, focusListener, communicationRoute, emitter::emitRouteChange)

  /** Registered only while JS observes volume, see [observeVolumeChanges]. */
  private val volumeChanges: SystemSubscription =
    VolumeChangeListener(emitter, ::systemVolume).let { listener ->
      BroadcastSubscription(context, listener, listener.getIntentFilter(), exported = false)
    }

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

  @RequiresApi(Build.VERSION_CODES.O)
  fun getCommunicationDevice(onComplete: (ReadableMap?) -> Unit) =
    runOnMain {
      onComplete(communicationSession.currentDevice()?.let(AudioDeviceDescriptions::describe))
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

  /** STREAM_MUSIC volume as a 0..1 fraction of its maximum, the scale of the volumeChange event. */
  fun systemVolume(): Double {
    val current = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC).toDouble()
    val max = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC).toDouble()
    return if (max > 0) current / max else 0.0
  }

  fun preferredSampleRate(): Double = audioManager.getProperty(AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE).toDouble()

  /** Ends the communication session, gives up focus and stops observing volume. */
  fun release() {
    runOnMain {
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
