// Registers React Native's AudioAPIModule, which installs the JSI bindings, before the core runs.
import './react-native/registerModule';

export * from './core-api';

// React components (Audio tag)
export * from './react-native/Audio';
export { default as Audio } from './react-native/Audio';
export { default as AudioControls } from './react-native/Audio/controls/AudioControls';
