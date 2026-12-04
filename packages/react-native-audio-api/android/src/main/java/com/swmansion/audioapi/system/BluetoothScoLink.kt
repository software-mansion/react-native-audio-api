package com.swmansion.audioapi.system

import android.Manifest
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.SystemClock
import android.util.Log
import androidx.annotation.RequiresApi
import androidx.core.content.ContextCompat
import java.lang.ref.WeakReference

/**
 * The Bluetooth SCO link a headset mic carries its audio over, and the media output pin that
 * link requires.
 *
 * The platform brings that link up for the communication device, never for a capture
 * stream's preferred device. Without it the stream opens on the headset and receives no
 * frames, so a recording on a headset mic has to bring the link up itself.
 *
 * While the link carries audio the headset cannot play media (Android suspends A2DP), so media
 * output is pinned through [NativeOutputRouting]:
 * - when the platform reports SCO audio up on a link this instance requested, to the link's
 *   SCO output;
 * - when it then reports SCO audio down, to the A2DP output of the headset whose SCO output was
 *   pinned (unpinned if that headset has none), because after a stream was routed to the SCO
 *   output explicitly the platform's own routing can keep sending media there, where it plays
 *   nothing. The next output device change hands the choice back to the platform; until then
 *   the restored streams stay on the headset even if the user picks another output in the
 *   system switcher.
 *
 * The pin follows the SCO audio state broadcast, never [bringUp] or [tearDown] and never the
 * communication-device listener: the communication route changes well before SCO audio comes
 * up or goes down, and a stream reopened in between lands on a device about to go silent.
 * Pins are only taken between [startObserving] and [stopObserving], so the unpin in
 * [stopObserving] is final. The pin moves AAudio streams only (Android 8.1+, where Oboe can
 * still fall back to OpenSL ES); OpenSL ES streams ignore it, and a stream whose pinned open
 * fails reopens on the platform's choice.
 *
 * On Android 12 (API 31), a link this process requested is released even if the process dies
 * before [tearDown]. Android drops a dead process's communication device, but Android 12 before
 * 12L never stops the SCO audio it started, so the headset stays in call audio and every app's
 * media stays silent. Each request is recorded in shared preferences until its [tearDown], and
 * the next process to create this class releases a link left behind with one. Android 13 before
 * its first quarterly release has the same bug, but it applies a communication device request
 * asynchronously, so the release's clear could land before its request and is not attempted.
 */
class BluetoothScoLink(
  private val audioManager: AudioManager,
  private val context: WeakReference<out Context>,
) {
  /**
   * Guards [started], [connected], [headsetMicAddress], [pinnedOutput] and [observing], and orders the
   * output pins taken from them. Taken after the input router's lock and [requestLock], never
   * before them; [onLinkLost] runs outside.
   */
  private val linkLock = Any()

  /**
   * Serializes [start]'s requests and [tearDown], so a failed request never resets [started]
   * while another request from this process holds the link, and a teardown never clears
   * [started] for a request that is still being made. Taken before [linkLock], never under it.
   */
  private val requestLock = Any()

  /** Whether this instance requested the link, so it only tears down its own. */
  private var started = false

  /**
   * Whether the link came up since [started] was set. A loss is only reported for a link that
   * was up, so a headset the platform keeps refusing is retried once per connection, not on
   * every refusal.
   */
  private var connected = false

  /** The mic the link was requested for; picks the matching SCO output. */
  private var headsetMicAddress: String? = null

  /** The output pin this instance holds; a SCO-down report only restores after its own SCO pin. */
  private var pinnedOutput: PinnedOutput = PinnedOutput.None

  private sealed interface PinnedOutput {
    object None : PinnedOutput

    /**
     * Carries the address of the headset whose SCO output was pinned, so its SCO-down restores
     * that headset even while a request for another one is pending.
     */
    data class Sco(
      val headsetAddress: String?,
    ) : PinnedOutput

    object HeadsetMedia : PinnedOutput
  }

  /** Between [startObserving] and [stopObserving]; no output is pinned outside it. */
  private var observing = false

  /** Runs when the link drops while [started]; see [startObserving]. */
  private var onLinkLost: (() -> Unit)? = null

  /** Android 12+: the communication device the platform routes to. */
  private var communicationDeviceListener: AudioManager.OnCommunicationDeviceChangedListener? = null

  /** The SCO audio state broadcast; before Android 12 it also reports a lost link. */
  private var scoStateReceiver: BroadcastReceiver? = null

  init {
    releaseLinkLeftByDeadProcess()
  }

  /**
   * Watches the link: calls [onLinkLost] when the platform routes communication away from the
   * headset while this instance still holds the link up, and moves the output pin with the SCO
   * audio state. Listeners fire on the main thread.
   */
  fun startObserving(onLinkLost: () -> Unit) {
    this.onLinkLost = onLinkLost
    synchronized(linkLock) { observing = true }
    val context = this.context.get() ?: return
    val followsRouteForLinkLoss = Build.VERSION.SDK_INT >= Build.VERSION_CODES.S

    if (followsRouteForLinkLoss) {
      val listener =
        AudioManager.OnCommunicationDeviceChangedListener { device ->
          onCommunicationRouteChanged(scoRouted = device?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
        }
      audioManager.addOnCommunicationDeviceChangedListener(ContextCompat.getMainExecutor(context), listener)
      communicationDeviceListener = listener
    }

    val receiver =
      object : BroadcastReceiver() {
        @Suppress("DEPRECATION")
        override fun onReceive(
          context: Context,
          intent: Intent,
        ) {
          val scoAudioConnected =
            when (intent.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, AudioManager.SCO_AUDIO_STATE_ERROR)) {
              AudioManager.SCO_AUDIO_STATE_CONNECTED -> true
              AudioManager.SCO_AUDIO_STATE_DISCONNECTED -> false
              else -> return
            }

          onScoAudioStateChanged(scoAudioConnected)
          if (!followsRouteForLinkLoss) {
            onCommunicationRouteChanged(scoRouted = scoAudioConnected)
          }
        }
      }

    // A system broadcast, so the receiver has to be exported on Android 14+.
    @Suppress("DEPRECATION")
    val filter = IntentFilter(AudioManager.ACTION_SCO_AUDIO_STATE_UPDATED)
    ContextCompat.registerReceiver(context, receiver, filter, ContextCompat.RECEIVER_EXPORTED)
    scoStateReceiver = receiver
  }

  fun stopObserving() {
    onLinkLost = null

    communicationDeviceListener?.let {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        audioManager.removeOnCommunicationDeviceChangedListener(it)
      }
    }
    communicationDeviceListener = null

    scoStateReceiver?.let { receiver -> context.get()?.unregisterReceiver(receiver) }
    scoStateReceiver = null

    // No SCO-down report or device change can arrive any more to unpin the output.
    synchronized(linkLock) {
      observing = false
      pinnedOutput = PinnedOutput.None
      NativeOutputRouting.pinOutputDevice(null)
    }
  }

  /** Drops the A2DP restore pin, if held; called on any output device added or removed. */
  fun clearRestorePin() {
    synchronized(linkLock) {
      if (pinnedOutput != PinnedOutput.HeadsetMedia) {
        return
      }

      pinnedOutput = PinnedOutput.None
      NativeOutputRouting.pinOutputDevice(null)
    }
  }

  private fun onCommunicationRouteChanged(scoRouted: Boolean) {
    val linkLost =
      synchronized(linkLock) {
        if (!started) {
          return
        }

        val wasConnected = connected
        connected = scoRouted
        wasConnected && !scoRouted
      }

    if (linkLost) {
      onLinkLost?.invoke()
    }
  }

  /** Pins the SCO output on SCO-up for our link, and the A2DP restore on SCO-down after our pin. */
  private fun onScoAudioStateChanged(scoAudioConnected: Boolean) {
    synchronized(linkLock) {
      if (scoAudioConnected) {
        if (started) {
          pinScoOutputLocked()
        }
        return
      }

      // Another app's link going down leaves output as it is.
      val scoPin = pinnedOutput as? PinnedOutput.Sco ?: return

      // Before Android 9 no address is known, so any A2DP output is taken. Otherwise only the
      // pinned headset's own: another headset's output would hold playback until the next
      // device change, and a missing one hands the choice back to the platform.
      val headsetMediaOutput =
        outputFor(
          AudioDeviceInfo.TYPE_BLUETOOTH_A2DP,
          audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).asIterable(),
          scoPin.headsetAddress,
          anyIfUnmatched = scoPin.headsetAddress == null,
        )
      pinnedOutput = if (headsetMediaOutput != null) PinnedOutput.HeadsetMedia else PinnedOutput.None
      NativeOutputRouting.pinOutputDevice(headsetMediaOutput?.id)
    }
  }

  private fun pinScoOutputLocked() {
    // A capture starting after stopObserving must not pin an output nothing will unpin.
    if (!observing) {
      return
    }

    val scoOutput =
      outputFor(
        AudioDeviceInfo.TYPE_BLUETOOTH_SCO,
        audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).asIterable(),
        headsetMicAddress,
      )
    pinnedOutput = PinnedOutput.Sco(scoOutput?.addressOrNull ?: headsetMicAddress)
    NativeOutputRouting.pinOutputDevice(scoOutput?.id)
  }

  /**
   * Brings the link up for [headsetMic] and waits for it.
   *
   * Blocks for up to [CONNECT_TIMEOUT_MS], so never call it on the main thread.
   *
   * @return false when the link could not be requested or did not come up in time; the
   *   request stays in place until [tearDown] so a late connection is not left dangling.
   */
  @RequiresApi(Build.VERSION_CODES.M)
  fun bringUp(headsetMic: AudioDeviceInfo): Boolean {
    if (!start(headsetMic) || !awaitConnected()) {
      return false
    }

    // A route that was already on the headset reports no change, so the link is marked up here.
    // Read again under the lock: a loss reported after the wait would otherwise be overwritten.
    return synchronized(linkLock) {
      connected = started && isConnected()
      connected
    }
  }

  /** Releases a link this instance started; does nothing otherwise. */
  fun tearDown() {
    synchronized(requestLock) {
      synchronized(linkLock) {
        if (!started) {
          return
        }

        // Cleared first, so the route change this causes is not taken for a lost link.
        started = false
        connected = false
      }

      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        audioManager.clearCommunicationDevice()
        recordLinkRequested(false)
      } else {
        @Suppress("DEPRECATION")
        audioManager.isBluetoothScoOn = false
        @Suppress("DEPRECATION")
        audioManager.stopBluetoothSco()
      }
    }
  }

  @RequiresApi(Build.VERSION_CODES.M)
  private fun start(headsetMic: AudioDeviceInfo): Boolean {
    // Before Android 12 the request below is silently ignored without this permission,
    // and waiting for a link that never comes up would only delay the recording.
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S && !hasPermission(Manifest.permission.MODIFY_AUDIO_SETTINGS)) {
      Log.w(TAG, "MODIFY_AUDIO_SETTINGS is not granted, cannot use the Bluetooth headset mic")
      return false
    }

    synchronized(requestLock) {
      // Set before the request, so a link-up report that arrives before it returns is not dropped.
      // A repeated request leaves the standing link's state alone.
      val previousHeadsetMicAddress: String?
      val alreadyStarted =
        synchronized(linkLock) {
          previousHeadsetMicAddress = headsetMicAddress
          headsetMicAddress = headsetMic.addressOrNull
          started.also { started = true }
        }
      recordLinkRequested(true)

      if (!requestLink(headsetMic.addressOrNull)) {
        synchronized(linkLock) {
          if (alreadyStarted) {
            // The standing link still belongs to the previous headset.
            headsetMicAddress = previousHeadsetMicAddress
          } else {
            started = false
            recordLinkRequested(false)
          }
        }
        Log.w(TAG, "Cannot route communication to the Bluetooth headset, its mic stays silent")
        return false
      }
    }

    // A link that was already carrying audio reports no change, so pin it now.
    synchronized(linkLock) {
      if (started && isScoAudioConnected()) {
        pinScoOutputLocked()
      }
    }
    return true
  }

  private fun requestLink(headsetAddress: String?): Boolean {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      val headset = outputFor(AudioDeviceInfo.TYPE_BLUETOOTH_SCO, audioManager.availableCommunicationDevices, headsetAddress)
      return headset != null && audioManager.setCommunicationDevice(headset)
    }

    @Suppress("DEPRECATION")
    audioManager.startBluetoothSco()
    @Suppress("DEPRECATION")
    audioManager.isBluetoothScoOn = true
    return true
  }

  /**
   * The output of [type] for [headsetAddress] among [devices]; when none matches, any output of
   * [type] if [anyIfUnmatched], else null.
   */
  private fun outputFor(
    type: Int,
    devices: Iterable<AudioDeviceInfo>,
    headsetAddress: String?,
    anyIfUnmatched: Boolean = true,
  ): AudioDeviceInfo? {
    val outputs = devices.filter { it.type == type }
    return outputs.firstOrNull { headsetAddress != null && it.addressOrNull == headsetAddress }
      ?: outputs.firstOrNull().takeIf { anyIfUnmatched }
  }

  /** The device's address, or null before Android 9, which has no API to read it. */
  private val AudioDeviceInfo.addressOrNull: String?
    get() = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) address else null

  private fun awaitConnected(): Boolean {
    val deadline = SystemClock.elapsedRealtime() + CONNECT_TIMEOUT_MS

    while (!isConnected()) {
      if (SystemClock.elapsedRealtime() >= deadline) {
        Log.w(TAG, "Bluetooth SCO link did not come up in time, the headset mic stays silent")
        return false
      }

      Thread.sleep(POLL_INTERVAL_MS)
    }

    return true
  }

  private fun isConnected(): Boolean {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      return audioManager.communicationDevice?.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
    }

    return isScoAudioConnected()
  }

  private fun isScoAudioConnected(): Boolean {
    // The state broadcast is sticky, so the last one can be read without a receiver.
    @Suppress("DEPRECATION")
    val lastScoState =
      context.get()?.registerReceiver(null, IntentFilter(AudioManager.ACTION_SCO_AUDIO_STATE_UPDATED))

    @Suppress("DEPRECATION")
    return lastScoState?.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, AudioManager.SCO_AUDIO_STATE_ERROR) ==
      AudioManager.SCO_AUDIO_STATE_CONNECTED
  }

  /**
   * Android 12 (API 31) only: records whether this process holds a link request, so the next
   * process can release it after a death. A request is written synchronously, so a kill right after it
   * still finds it; [start] never runs on the main thread. Once a request can run, an erase
   * runs under [requestLock] and only while [started] is false, so a concurrent request's record
   * is never dropped; the constructor's erase precedes every request.
   */
  private fun recordLinkRequested(requested: Boolean) {
    if (Build.VERSION.SDK_INT != Build.VERSION_CODES.S) {
      return
    }

    val record = linkRecord()?.edit()?.putBoolean(LINK_REQUESTED_KEY, requested) ?: return
    if (requested) record.commit() else record.apply()
  }

  private fun linkRecord() = context.get()?.getSharedPreferences(LINK_RECORD_NAME, Context.MODE_PRIVATE)

  /**
   * Releases a link a dead process of this app left up. Registering on the SCO device while its
   * audio is still up starts nothing new, and the clear that follows takes the platform's normal
   * stop path; a link another app still requests stays up, because SCO stays requested.
   */
  private fun releaseLinkLeftByDeadProcess() {
    if (Build.VERSION.SDK_INT != Build.VERSION_CODES.S) {
      return
    }

    val record = linkRecord() ?: return
    if (!record.getBoolean(LINK_REQUESTED_KEY, false)) {
      return
    }

    // During a call the request fails and the platform reports SCO audio down although it is
    // up, so the record waits for a launch outside the call.
    if (audioManager.mode != AudioManager.MODE_NORMAL) {
      return
    }

    val leftLink = audioManager.communicationDevice?.takeIf { it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO }
    if (leftLink != null && audioManager.setCommunicationDevice(leftLink)) {
      audioManager.clearCommunicationDevice()
    }
    recordLinkRequested(false)
  }

  private fun hasPermission(permission: String): Boolean {
    val context = this.context.get() ?: return false
    return ContextCompat.checkSelfPermission(context, permission) == PackageManager.PERMISSION_GRANTED
  }

  private companion object {
    const val TAG = "BluetoothScoLink"
    const val CONNECT_TIMEOUT_MS = 3000L
    const val POLL_INTERVAL_MS = 50L
    const val LINK_RECORD_NAME = "com.swmansion.audioapi.BluetoothScoLink"
    const val LINK_REQUESTED_KEY = "linkRequested"
  }
}
