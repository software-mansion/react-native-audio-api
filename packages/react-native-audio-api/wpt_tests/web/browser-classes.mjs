// The browser's own classes, which the web build needs after its own have taken their place. Imported
// before any of its modules, see wpt.mjs.
const { Audio } = window;
const classes = { Audio, atob: (text) => atob(text) };
for (const name of Object.getOwnPropertyNames(window)) {
  if (/^(Offline)?Audio|Node$|^PeriodicWave$/.test(name)) {
    classes[name] = window[name];
  }
}

export { classes as globalThis, classes as window };
