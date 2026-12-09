export const globalTag = '__rnaaCstStretch';
const eventTitle = 'rnaaCstStretchLoaded';

let globalWasmPromise: Promise<void> | null = null;

/**
 * Loads `${pathPrefix}/signalsmithStretch.mjs` once per page. The first call
 * picks the prefix; later calls return the same promise. Rejects when the file
 * cannot be loaded, and a later call then retries.
 */
const LoadCustomWasm = async (pathPrefix: string = ''): Promise<void> => {
  if (typeof window === 'undefined') {
    return;
  }

  if (globalWasmPromise) {
    return globalWasmPromise;
  }

  const moduleUrl = `${pathPrefix}/signalsmithStretch.mjs`;

  globalWasmPromise = new Promise<void>((resolve, reject) => {
    const loadScript = document.createElement('script');
    loadScript.type = 'module';
    loadScript.textContent = `
      import SignalsmithStretch from '${moduleUrl}';
      window.${globalTag} = SignalsmithStretch;
      window.postMessage('${eventTitle}');
    `;

    const cleanUp = () => {
      window.removeEventListener('message', onScriptLoaded);
      loadScript.remove();
    };

    function onScriptLoaded(event: MessageEvent<string>) {
      if (event.data !== eventTitle) {
        return;
      }

      cleanUp();
      resolve();
    }

    // An inline module script fires `error` when one of its imports fails to load.
    loadScript.addEventListener('error', () => {
      cleanUp();
      globalWasmPromise = null;
      reject(
        new Error(
          `react-native-audio-api: failed to load ${moduleUrl}, which pitchCorrection needs on web. ` +
            'Copy it into your public folder with `npx setup-rn-audio-api-web public/react-native-audio-api`, ' +
            'or call LoadCustomWasm(prefix) with the path you serve it from.'
        )
      );
    });

    window.addEventListener('message', onScriptLoaded);
    document.head.appendChild(loadScript);
  });

  return globalWasmPromise;
};

export default LoadCustomWasm;
