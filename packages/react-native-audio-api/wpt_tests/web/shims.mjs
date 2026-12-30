// Stands in for node:test, node:assert/strict and node:module in a browser, as far as the engine
// tests need them. See run.mjs.
import OfflineAudioContext from '../../lib/module/web-core/OfflineAudioContext.web.js';

const tests = [];
let suite = '';

export const describe = (name, body) => {
  const outer = suite;
  suite += `${name}: `;
  body();
  suite = outer;
};
export const test = (name, body) => tests.push([suite + name, body]);

export async function run(report, filter) {
  for (const [name, body] of tests.filter(([name]) => name.includes(filter))) {
    let error = null;
    try {
      const timeout = new Promise((_resolve, reject) => {
        setTimeout(reject, 20_000, new Error('timed out'));
      });
      await Promise.race([body(), timeout]);
    } catch (e) {
      error = String(e?.stack ?? e);
    }
    await report({ name, error });
  }
  await report({ isDone: true });
}

function check(isRight, message) {
  if (!isRight) {
    throw message instanceof Error ? message : new Error(message);
  }
}
const isDeepEqual = (a, b) => JSON.stringify(a) === JSON.stringify(b);
export default {
  ok: (value, message = 'not ok') => check(value, message),
  equal: (a, b, message = `${a} is not ${b}`) =>
    check(Object.is(a, b), message),
  deepEqual: (a, b, message = '') =>
    check(
      isDeepEqual(a, b),
      `${message}: ${JSON.stringify(a)} is not ${JSON.stringify(b)}`
    ),
};

// The engine tests load the native engine with `require`; here they get the web build.
export const createRequire = () => () => ({ OfflineAudioContext });
