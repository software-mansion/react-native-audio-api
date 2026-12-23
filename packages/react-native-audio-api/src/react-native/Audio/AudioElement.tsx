import React from 'react';

import type AudioTagController from '../../Audio/AudioTagController';
import AudioControls from './controls/AudioControls';

type AudioElementProps = {
  controller: AudioTagController;
  controls: boolean;
};

export default function AudioElement({ controls }: AudioElementProps) {
  return controls ? <AudioControls /> : null;
}
