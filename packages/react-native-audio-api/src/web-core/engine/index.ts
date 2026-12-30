import { NotSupportedError } from '../../errors';
import { processorSource } from './bufferSourceProcessor';
import wasmBase64 from './bufferSourceWasm';

type Context = globalThis.BaseAudioContext;

/** What the engine knows about one source, see `EngineSource`. */
interface Releasable {
  release(isAudioThreadGone: boolean): void;
}

const loadings = new WeakMap<Context, Promise<void>>();
const loaded = new WeakSet<Context>();

/**
 * What was sent to the audio thread and has not arrived there yet: new sources,
 * and changes to them.
 */
const deliveries = new WeakMap<Context, Set<Promise<void>>>();

/**
 * Like the browser's own, a started source stays alive until it has ended, or
 * until nobody holds its context anymore: a source that is cut off by the end
 * of an offline render, or by `close()`, never ends.
 */
const startedSources = new WeakMap<Context, Set<Releasable>>();

export function assertEngineSupported(context: Context): void {
  if (!context.audioWorklet) {
    throw new NotSupportedError(
      'AudioBufferSourceNode needs AudioWorklet, which browsers offer only on pages served over HTTPS or from localhost.'
    );
  }
}

export const isEngineReady = (context: Context): boolean => loaded.has(context);

/**
 * Loads the C++ engine into the context's worklet, once. A source started
 * before that is done starts late, but loses nothing.
 */
export function loadEngine(context: Context): Promise<void> {
  let loading = loadings.get(context);
  if (!loading) {
    loading = addEngineModule(context);
    loadings.set(context, loading);
    loading.catch(() => {});
  }
  return loading;
}

async function addEngineModule(context: Context): Promise<void> {
  const source = processorSource(wasmBase64);
  const url = URL.createObjectURL(
    new Blob([source], { type: 'text/javascript' })
  );
  try {
    await context.audioWorklet.addModule(url);
  } catch {
    // Pages without an origin, like a file, can't load a blob. Not the first
    // choice, because security policies allow data: less often.
    await context.audioWorklet.addModule(
      `data:text/javascript,${encodeURIComponent(source)}`
    );
  } finally {
    URL.revokeObjectURL(url);
  }
  loaded.add(context);
}

export function trackDelivery(context: Context, arrival: Promise<void>): void {
  const pending = deliveries.get(context) ?? new Set();
  deliveries.set(context, pending);
  const delivery = arrival.then(() => {
    pending.delete(delivery);
  });
  pending.add(delivery);
}

/**
 * Resolves once all sources of `context` are known to the audio thread as they
 * are now. An offline render has to wait for it, because it does not run at the
 * pace of a clock and would be done before they arrive.
 */
export async function whenSourcesHaveArrived(context: Context): Promise<void> {
  // A source that cannot load reports it itself.
  await loadings.get(context)?.catch(() => {});
  await Promise.all(Array.from(deliveries.get(context) ?? []));
}

export function keepAlive(context: Context, source: Releasable): void {
  const sources = startedSources.get(context) ?? new Set();
  startedSources.set(context, sources.add(source));
}

export function letGo(context: Context, source: Releasable): void {
  startedSources.get(context)?.delete(source);
}

/** To be called when `context` is closed or has rendered. */
export function releaseSources(
  context: Context,
  isAudioThreadGone: boolean
): void {
  startedSources
    .get(context)
    ?.forEach((source) => source.release(isAudioThreadGone));
  startedSources.delete(context);
}
