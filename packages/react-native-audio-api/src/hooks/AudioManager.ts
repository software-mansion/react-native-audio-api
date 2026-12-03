// The hooks' AudioManager, resolved per host by file suffix: React Native and NitroUI get the
// host-independent one (NitroUI's bundler has no suffix resolution, so it must not be `../api`,
// which loads React Native), the web build gets the browser one from `AudioManager.web.ts`.
export { default as AudioManager } from '../system';
