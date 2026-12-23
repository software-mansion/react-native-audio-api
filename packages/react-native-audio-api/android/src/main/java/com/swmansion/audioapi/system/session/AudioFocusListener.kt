package com.swmansion.audioapi.system.session

import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.util.Log
import androidx.annotation.RequiresApi
import com.swmansion.audioapi.system.AudioEvent
import com.swmansion.audioapi.system.AudioEventDispatcher
import com.swmansion.audioapi.system.LogTag
import java.lang.ref.WeakReference

class AudioFocusListener(
  private val audioManager: WeakReference<AudioManager>,
  private val eventDispatcher: AudioEventDispatcher,
  private val mainHandler: Handler,
  private val isCommunicationSessionActive: () -> Boolean,
) : AudioManager.OnAudioFocusChangeListener {
  private var focusRequest: AudioFocusRequest? = null
  private var hasLegacyFocusRequest = false
  private var isTransientLoss: Boolean = false
  private var communicationFocusRequest: AudioFocusRequest? = null

  override fun onAudioFocusChange(focusChange: Int) {
    val hasCommunicationFocus = communicationFocusRequest != null
    if (focusRequest == null && !hasLegacyFocusRequest && !hasCommunicationFocus) {
      return
    }
    if (hasCommunicationFocus && !isCommunicationSessionActive()) {
      return
    }

    Log.d(TAG, "onAudioFocusChange: $focusChange")
    when (focusChange) {
      AudioManager.AUDIOFOCUS_LOSS, AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
        isTransientLoss = focusChange == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT
        emitInterruption("began", shouldResume = false)
      }

      AudioManager.AUDIOFOCUS_GAIN -> {
        // Read before the reset: only a transient loss resumes.
        emitInterruption("ended", shouldResume = isTransientLoss)
        isTransientLoss = false
      }

      AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK -> {
        isTransientLoss = hasCommunicationFocus
        eventDispatcher.broadcastEvent(AudioEvent.DUCK)
      }
    }
  }

  private fun emitInterruption(
    type: String,
    shouldResume: Boolean,
  ) {
    eventDispatcher.broadcastEvent(
      AudioEvent.INTERRUPTION,
      mapOf("type" to type, "shouldResume" to shouldResume, "source" to "audio"),
    )
  }

  fun requestAudioFocus(focus: Int) {
    if (communicationFocusRequest != null) {
      return
    }
    abandonAudioFocus()
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      focusRequest =
        AudioFocusRequest
          .Builder(focus)
          .setOnAudioFocusChangeListener(this, mainHandler)
          .build()
          .also { audioManager.get()?.requestAudioFocus(it) }
    } else {
      val result = audioManager.get()?.requestAudioFocus(this, AudioManager.STREAM_MUSIC, focus)
      hasLegacyFocusRequest = result == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
    }
  }

  fun abandonAudioFocus() {
    if (communicationFocusRequest != null) {
      return
    }
    val request = focusRequest
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && request != null) {
      audioManager.get()?.abandonAudioFocusRequest(request)
      focusRequest = null
    } else {
      audioManager.get()?.abandonAudioFocus(this)
      hasLegacyFocusRequest = false
    }
    isTransientLoss = false
  }

  @RequiresApi(Build.VERSION_CODES.O)
  fun requestCommunicationAudioFocus(): Boolean {
    if (communicationFocusRequest != null) {
      return true
    }

    abandonAudioFocus()

    val request =
      AudioFocusRequest
        .Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
        .setAudioAttributes(
          AudioAttributes
            .Builder()
            .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
            .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
            .build(),
        ).setAcceptsDelayedFocusGain(false)
        .setWillPauseWhenDucked(true)
        .setOnAudioFocusChangeListener(this, mainHandler)
        .build()

    val granted = audioManager.get()?.requestAudioFocus(request) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
    if (granted) communicationFocusRequest = request
    return granted
  }

  @RequiresApi(Build.VERSION_CODES.O)
  fun abandonCommunicationAudioFocus() {
    communicationFocusRequest?.let { audioManager.get()?.abandonAudioFocusRequest(it) }
    communicationFocusRequest = null
    isTransientLoss = false
  }

  private companion object {
    const val TAG = LogTag.PREFIX + "AudioFocusListener"
  }
}
