import React, { useCallback } from 'react';

import type AudioTagController from '../../Audio/AudioTagController.web';

type AudioElementProps = {
  controller: AudioTagController;
  controls: boolean;
};

/** The `<audio>` element the web tag plays through, with the browser's controls. */
export default function AudioElement({
  controller,
  controls,
}: AudioElementProps) {
  const attachElement = useCallback(
    (element: HTMLAudioElement | null) => controller.attachElement(element),
    [controller]
  );

  return <audio ref={attachElement} controls={controls} />;
}
