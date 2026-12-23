/**
 * WPT-only shim: AudioParam attributes enumerable on the interface prototype.
 *
 * Web IDL attributes are enumerable accessors on the interface prototype, and
 * audioparam-nominal-range.html discovers params with
 * `Object.keys(node.__proto__)`. The library's class getters are already on
 * the prototype but, like every class accessor, non-enumerable.
 */

// Leaf interfaces, as Web IDL places them (AudioBufferSourceNode, not its base).
const AUDIO_PARAM_ATTRIBUTES = {
  AudioBufferSourceNode: ['playbackRate', 'detune'],
  AudioListener: [
    'positionX',
    'positionY',
    'positionZ',
    'forwardX',
    'forwardY',
    'forwardZ',
    'upX',
    'upY',
    'upZ',
  ],
  BiquadFilterNode: ['frequency', 'detune', 'Q', 'gain'],
  ConstantSourceNode: ['offset'],
  DelayNode: ['delayTime'],
  GainNode: ['gain'],
  OscillatorNode: ['frequency', 'detune'],
  PannerNode: [
    'positionX',
    'positionY',
    'positionZ',
    'orientationX',
    'orientationY',
    'orientationZ',
  ],
  StereoPannerNode: ['pan'],
};

export function exposeReadonlyAttributes(window) {
  for (const [className, names] of Object.entries(AUDIO_PARAM_ATTRIBUTES)) {
    const proto = window[className]?.prototype;
    if (proto == null) {
      continue;
    }

    for (const name of names) {
      let owner = proto;
      while (owner != null && !Object.hasOwn(owner, name)) {
        owner = Object.getPrototypeOf(owner);
      }
      if (owner == null) {
        throw new Error(`${className}.${name} has no getter to expose`);
      }

      const descriptor = Object.getOwnPropertyDescriptor(owner, name);
      // Prototypes are shared by every test window: the first setup() wins.
      if (owner === proto && descriptor.enumerable) {
        continue;
      }
      Object.defineProperty(proto, name, { ...descriptor, enumerable: true });
    }
  }
}
