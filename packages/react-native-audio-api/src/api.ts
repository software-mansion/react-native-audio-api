// Registers React Native's AudioAPIModule, which installs the JSI bindings, before the core runs.
import './AudioAPIModule/reactNative';

export * from './core-api';

// React components (Audio tag)
export * from './Audio';
export { default as Audio } from './Audio';
export { default as AudioControls } from './Audio/controls/AudioControls';
