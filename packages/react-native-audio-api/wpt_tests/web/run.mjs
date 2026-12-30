// Runs the engine tests of buffer sources, and what only the web has, in Chrome on the built web
// library (lib/module). Usage: node wpt_tests/web/run.mjs [part of a test's name]
import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import path from 'node:path';

import { openInChrome } from './chrome.mjs';

const ROOT = path.resolve(import.meta.dirname, '../..');
const FILES = ['engine/buffer-source.test.mjs', 'web/buffer-source.test.mjs'];
const TIMEOUT_MS = 55_000;

const shims = '/wpt_tests/web/shims.mjs';
const page = `<!doctype html>
<script type="importmap">${JSON.stringify({
  imports: {
    'node:test': shims,
    'node:assert/strict': shims,
    'node:module': shims,
  },
})}</script>
<script type="module">
const report = (result) => fetch('/', { method: 'POST', body: JSON.stringify(result) });
addEventListener('error', (e) => report({ log: e.message }));
addEventListener('unhandledrejection', (e) => report({ log: String(e.reason?.stack ?? e.reason) }));
const { error } = console;
console.error = (...args) => { error(...args); report({ log: args.map((x) => x?.stack ?? x).join(' ') }); };
${FILES.map((file) => `await import('/wpt_tests/${file}');`).join('\n')}
(await import('${shims}')).run(report, ${JSON.stringify(process.argv[2] ?? '')});
</script>`;

let failures = 0;
let passes = 0;
let closeChrome;

function finish(problem) {
  if (problem) {
    console.error(problem);
  }
  console.log(`${passes} passed, ${failures} failed`);
  process.exitCode = problem || failures > 0 || passes === 0 ? 1 : 0;
  server.close();
  server.closeAllConnections();
  clearTimeout(timer);
  closeChrome();
}

const server = createServer(async (request, response) => {
  if (request.method === 'POST') {
    const { name, error, log, isDone } = JSON.parse(
      Buffer.concat(await Array.fromAsync(request))
    );
    response.end();
    if (isDone) {
      finish();
    } else if (log) {
      console.error('page:', log);
    } else {
      console.log(
        `${error ? '✖' : '✔'} ${name}${error ? `\n    ${error}` : ''}`
      );
      error ? failures++ : passes++;
    }
    return;
  }
  const { pathname } = new URL(request.url, 'http://localhost');
  try {
    const body =
      pathname === '/' ? page : readFileSync(path.join(ROOT, pathname));
    response.setHeader(
      'content-type',
      pathname === '/' ? 'text/html' : 'text/javascript'
    );
    response.end(body);
  } catch {
    response.statusCode = 404;
    response.end();
    if (pathname !== '/favicon.ico') {
      finish(`The page asked for ${pathname}, which does not exist.`);
    }
  }
});
const timer = setTimeout(finish, TIMEOUT_MS, 'timed out');
server.listen(0, '127.0.0.1', () => {
  closeChrome = openInChrome(`http://127.0.0.1:${server.address().port}/`);
});
