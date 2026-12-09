import { AudioEventEmitter, AudioEventSubscription } from '../../events';
import type { IAudioEventEmitter, IAudioManager } from '../../jsi-interfaces';
import { audioEventEmitter, audioManager } from '../backend';
import type {
  NotificationCallback,
  NotificationManager,
  RecordingNotificationEventName,
  RecordingNotificationInfo,
} from './types';

class RecordingNotificationManager implements NotificationManager<
  RecordingNotificationInfo,
  RecordingNotificationEventName
> {
  private notificationKey = 'react-native-audio-api-recording';
  private audioEventEmitter: AudioEventEmitter;

  constructor(
    private readonly platform: IAudioManager,
    events: IAudioEventEmitter
  ) {
    this.audioEventEmitter = new AudioEventEmitter(events);
  }

  /**
   * Show the notification with metadata or update if already visible.
   *
   * @param info - The info to be displayed.
   * @returns Promise that resolves after creating notification.
   */
  async show(info: RecordingNotificationInfo): Promise<void> {
    await this.platform.showNotification(
      'recording',
      this.notificationKey,
      info as Record<string, string | number | boolean | undefined>
    );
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
  addEventListener<T extends RecordingNotificationEventName>(
    eventName: T,
    callback: NotificationCallback<T>
  ): AudioEventSubscription {
    return this.audioEventEmitter.addAudioEventListener(eventName, callback);
  }
}

export default new RecordingNotificationManager(
  audioManager,
  audioEventEmitter
);
