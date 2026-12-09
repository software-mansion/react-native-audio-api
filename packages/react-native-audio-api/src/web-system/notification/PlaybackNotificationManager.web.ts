/* eslint-disable @typescript-eslint/no-unused-vars */

import type { AudioEventSubscription } from '../../events';
import type {
  NotificationEvents,
  NotificationManager,
  PlaybackControlName,
  PlaybackNotificationEventName,
  PlaybackNotificationInfo,
} from '../../system';
import { notSupportedOnWeb } from '../../web-core/NotSupportedOnWeb.web';

/**
 * Web has no system notifications. Requests to show one reject with
 * NotSupportedError; hide, isActive and listeners answer truthfully (nothing is
 * shown, no event fires), so shared cleanup and subscription code keeps
 * working.
 */
class PlaybackNotificationManager implements NotificationManager<
  PlaybackNotificationInfo,
  PlaybackNotificationEventName
> {
  show(info: PlaybackNotificationInfo): Promise<void> {
    return Promise.reject(
      notSupportedOnWeb('PlaybackNotificationManager.show')
    );
  }

  hide(): Promise<void> {
    return Promise.resolve();
  }

  enableControl(control: PlaybackControlName, enabled: boolean): Promise<void> {
    return Promise.reject(
      notSupportedOnWeb('PlaybackNotificationManager.enableControl')
    );
  }

  isActive(): Promise<boolean> {
    return Promise.resolve(false);
  }

  addEventListener<T extends PlaybackNotificationEventName>(
    eventName: T,
    callback: (event: NotificationEvents[T]) => void
  ): AudioEventSubscription {
    return { remove: () => {} } as unknown as AudioEventSubscription;
  }
}

export default new PlaybackNotificationManager();
