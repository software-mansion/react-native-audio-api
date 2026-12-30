// Runs the engine tests of buffer sources, and what only the web has, in Chrome on the built web
// library (lib/module). Usage: node wpt_tests/web/run.mjs [part of a test's name]
import { spawn } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import path from 'node:path';

const ROOT = path.resolve(import.meta.dirname, '../..');
const FILES = ['engine/buffer-source.test.mjs', 'web/buffer-source.test.mjs'];
const CHROME =
  process.env.CHROME ??
  (process.platform === 'darwin'
    ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
    : 'google-chrome');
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

const profile = mkdtempSync(path.join(tmpdir(), 'rnaa-web-tests-'));
let failures = 0;
let passes = 0;
let chrome;

function finish(problem) {
  if (problem) {
    console.error(problem);
  }
  console.log(`${passes} passed, ${failures} failed`);
  process.exitCode = problem || failures > 0 || passes === 0 ? 1 : 0;
  server.close();
  server.closeAllConnections();
  clearTimeout(timer);
  chrome.once('exit', () =>
    rmSync(profile, { recursive: true, force: true, maxRetries: 5 })
  );
  chrome.kill();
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
  chrome = spawn(
    CHROME,
    [
      '--headless=new',
      '--autoplay-policy=no-user-gesture-required',
      '--no-first-run',
      `--user-data-dir=${profile}`,
      `http://127.0.0.1:${server.address().port}/`,
    ],
    { stdio: 'ignore' }
  );
});
process.on('exit', () => chrome?.kill());
