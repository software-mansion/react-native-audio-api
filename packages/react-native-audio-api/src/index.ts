// React Native's entry. The registration and the <Audio> component stay here and not
// in './api': other frameworks load './api' after registering their own module.
import './react/registerModule';

export * from './api';

// React components (Audio tag)
export * from './react/Audio';
export { default as Audio } from './react/Audio';
export { default as AudioControls } from './react/Audio/controls/AudioControls';

// Note: hooks are (and always should!) rely only on imports from './api'
// to be able to use them both in RN and Web environments.
// Thus they can/have to be exported here.
export * from './hooks';
