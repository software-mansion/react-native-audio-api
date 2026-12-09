/* eslint-disable @typescript-eslint/no-unused-vars */

import type { AudioEventSubscription } from '../../events';
import type {
  NotificationEvents,
  NotificationManager,
  RecordingNotificationEventName,
  RecordingNotificationInfo,
} from '../../system';
import { notSupportedOnWeb } from '../../web-core/NotSupportedOnWeb.web';

/**
 * Web has no system notifications. Requests to show one reject with
 * NotSupportedError; hide, isActive and listeners answer truthfully (nothing is
 * shown, no event fires), so shared cleanup and subscription code keeps
 * working.
 */
class RecordingNotificationManager implements NotificationManager<
  RecordingNotificationInfo,
  RecordingNotificationEventName
> {
  show(info: RecordingNotificationInfo): Promise<void> {
    return Promise.reject(
      notSupportedOnWeb('RecordingNotificationManager.show')
    );
  }

  hide(): Promise<void> {
    return Promise.resolve();
  }

  isActive(): Promise<boolean> {
    return Promise.resolve(false);
  }

  addEventListener<T extends RecordingNotificationEventName>(
    eventName: T,
    callback: (event: NotificationEvents[T]) => void
  ): AudioEventSubscription {
    return { remove: () => {} } as unknown as AudioEventSubscription;
  }
}

export default new RecordingNotificationManager();
