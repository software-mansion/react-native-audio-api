import { AudioEventEmitter, AudioEventSubscription } from '../../events';
import type { IAudioEventEmitter, IAudioManager } from '../../jsi-interfaces';
import { audioEventEmitter, audioManager } from '../backend';
import type {
  NotificationCallback,
  NotificationManager,
  PlaybackControlName,
  PlaybackNotificationEventName,
  PlaybackNotificationInfo,
} from './types';
import { clamp } from '../../utils';

const DEFAULT_SKIP_INTERVAL_SECONDS = 15;
const MIN_SKIP_INTERVAL_SECONDS = 1;
const MAX_SKIP_INTERVAL_SECONDS = 120;

class PlaybackNotificationManager implements NotificationManager<
  PlaybackNotificationInfo,
  PlaybackNotificationEventName
> {
  private notificationKey = 'playback';
  private audioEventEmitter: AudioEventEmitter;
  private skipIntervalSeconds = DEFAULT_SKIP_INTERVAL_SECONDS;

  constructor(
    private readonly platform: IAudioManager,
    events: IAudioEventEmitter
  ) {
    this.audioEventEmitter = new AudioEventEmitter(events);
  }

  /**
   * Show the notification with metadata or update if already visible.
   * Automatically creates the notification on first call.
   *
   * @param info - The info to be displayed.
   * @returns Promise that resolves after creating notification.
   */
  async show(info: PlaybackNotificationInfo): Promise<void> {
    if (info.skipInterval !== undefined) {
      this.skipIntervalSeconds = clamp(
        info.skipInterval,
        MIN_SKIP_INTERVAL_SECONDS,
        MAX_SKIP_INTERVAL_SECONDS
      );
    }

    await this.platform.showNotification('playback', this.notificationKey, {
      ...info,
      skipInterval: this.skipIntervalSeconds,
    });
  }

  /**
   * Hide the notification.
   *
   * @returns Promise that resolves after hiding notification.
   */
  async hide(): Promise<void> {
    await this.platform.hideNotification(this.notificationKey);
  }

  /**
   * Enable or disable a specific playback control.
   *
   * @param control - The control to enable or disable on the notification.
   * @param enabled - Whether to enable (true) or disable (false) the control.
   * @returns Promise that resolves after showing modified notification.
   */
  async enableControl(
    control: PlaybackControlName,
    enabled: boolean
  ): Promise<void> {
    const params = { control, enabled };
    await this.platform.showNotification(
      'playback',
      this.notificationKey,
      params
    );
  }

  /**
   * Check if the notification is currently active.
   *
   * @returns Promise that resolves to whether notification is active.
   */
  async isActive(): Promise<boolean> {
    return await this.platform.isNotificationActive(this.notificationKey);
  }

  /**
   * Add an event listener for notification actions.
   *
   * @param eventName - The event name to listen for.
   * @param callback - The callback to invoke on event.
   * @returns Class that represents the subscription.
   */
  addEventListener<T extends PlaybackNotificationEventName>(
    eventName: T,
    callback: NotificationCallback<T>
  ): AudioEventSubscription {
    return this.audioEventEmitter.addAudioEventListener(eventName, callback);
  }
}

export default new PlaybackNotificationManager(audioManager, audioEventEmitter);
