// Runs the WPT files that native runs against the built web library (lib/module) in Chrome.
import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import path from 'node:path';

import { program } from 'commander';

import {
  buildReport,
  WptResultsCollector,
  writeReportFiles,
} from '../wpt/wpt-results.mjs';
import {
  collectSelectedTestPaths,
  getProfileAllowlist,
} from '../wpt/wpt-shared.mjs';
import { openInChrome } from './chrome.mjs';

const ROOT = path.resolve(import.meta.dirname, '../..');
const PAGES_AT_ONCE = 4;
// More than the 60 s that testharness.js gives its long tests.
const PAGE_TIMEOUT_MS = 70_000;

const options = program
  .option('--filter <regexp>', 'Only files whose path matches', '.*')
  .option('--report-json <path>', 'Write the results for wpt-compare.mjs')
  .option('--allow-failures', 'Exit 0 even when tests fail', false)
  .parse()
  .opts();

const files = collectSelectedTestPaths({ filterRegexp: options.filter });
const startedAt = Date.now();

const read = (file) => readFileSync(path.join(ROOT, file), 'utf8');

const driver = `<!doctype html><body><script>
const files = ${JSON.stringify(files)};
const runFile = (file) => new Promise((resolve) => {
  const frame = document.createElement('iframe');
  const finish = (tests) => {
    clearTimeout(timer);
    removeEventListener('message', receive);
    frame.remove();
    resolve({ file, tests });
  };
  // testharness.js posts messages of its own.
  const receive = ({ source, data }) => {
    if (source === frame.contentWindow && 'wptResults' in data) finish(data.wptResults);
  };
  const timer = setTimeout(finish, ${PAGE_TIMEOUT_MS}, null);
  addEventListener('message', receive);
  frame.src = '/wpt_tests/webaudio/' + file;
  document.body.append(frame);
});
const runNext = async () => {
  while (files.length > 0) {
    const result = await runFile(files.shift());
    await fetch('/', { method: 'POST', body: JSON.stringify(result) });
  }
};
for (let i = 0; i < ${PAGES_AT_ONCE}; i++) runNext();
</script>`;

// The listener is for errors of the setup: writing the test into the page removes it.
const testPage = `<script>
addEventListener('error', () => parent.postMessage({ wptResults: null }, '*'), true);
</script>
<script type="module" src="/wpt_tests/web/wpt-page.mjs"></script>`;

const harnessReport = `add_completion_callback((tests) => {
  const wptResults = tests.map(({ name, status }) => ({ name, passed: status === 0 }));
  parent.postMessage({ wptResults }, '*');
});`;

// The classes of the public API that stand for one of the browser.
const api = () =>
  read('lib/module/api.web.js')
    .match(/^export \{ default as \w+ \} from "\.\/web-core\/.*$/gm)
    .join('\n')
    .replaceAll('"./', '"/lib/module/');

function serve({ pathname, search }) {
  if (pathname === '/') {
    return driver;
  }
  if (pathname === '/wpt_tests/web/api.mjs') {
    return api();
  }
  if (pathname === '/resources/testharness.js') {
    return read('node_modules/wpt-runner/testharness/testharness.js');
  }
  if (pathname === '/resources/testharnessreport.js') {
    return harnessReport;
  }
  if (pathname.startsWith('/webaudio/')) {
    return readFileSync(path.join(ROOT, 'wpt_tests', pathname));
  }
  if (pathname.startsWith('/lib/module/web-core/')) {
    return `import { globalThis, window } from '/wpt_tests/web/browser-classes.mjs';\n${read(pathname)}`;
  }
  if (pathname.endsWith('.html') && !search) {
    return testPage;
  }
  if (pathname.endsWith('.window.html')) {
    return `<!doctype html>
<script src="/resources/testharness.js"></script>
<script src="/resources/testharnessreport.js"></script>
<script src="${pathname.replace(/html$/, 'js')}"></script>`;
  }
  return readFileSync(path.join(ROOT, pathname));
}

const TYPES = {
  '.js': 'text/javascript',
  '.mjs': 'text/javascript',
  '.wav': 'audio/wav',
};
const results = new Map();
let closeChrome;
let timer;

const waitForResult = () => {
  clearTimeout(timer);
  timer = setTimeout(finish, PAGE_TIMEOUT_MS + 10_000);
};

function finish() {
  clearTimeout(timer);
  closeChrome();
  server.close();
  server.closeAllConnections();

  const collector = new WptResultsCollector();
  let passes = 0;
  let failures = 0;
  for (const file of files) {
    const tests = results.get(file);
    if (!tests) {
      collector.markFileCrashed(file, 'timeout');
      console.log(`${file}\n  no results`);
      failures++;
      continue;
    }
    collector.startSuite(file);
    const failed = tests.filter(({ passed }) => !passed);
    tests.forEach(({ name, passed }) =>
      passed ? collector.pass() : collector.fail(name)
    );
    passes += tests.length - failed.length;
    failures += failed.length;
    if (failed.length > 0) {
      console.log(file, ...failed.map(({ name }) => `\n  × ${name}`));
    }
  }
  console.log(
    `\n${passes} passed, ${failures} failed in ${files.length} files`
  );

  if (options.reportJson) {
    const report = buildReport({
      collector,
      profile: 'smoke',
      filterRegexp: options.filter,
      includeCrashtests: false,
      profileAllowlist: getProfileAllowlist(),
      durationMs: Date.now() - startedAt,
    });
    report.engine = 'react-native-audio-api (web build in Chrome)';
    writeReportFiles({ report, jsonPath: options.reportJson });
  }
  // Without a single pass, it is the run that is broken.
  process.exitCode =
    passes === 0 || (failures > 0 && !options.allowFailures) ? 1 : 0;
}

const server = createServer(async (request, response) => {
  if (request.method === 'POST') {
    const { file, tests } = JSON.parse(
      Buffer.concat(await Array.fromAsync(request))
    );
    response.end();
    results.set(file, tests);
    waitForResult();
    if (results.size === files.length) {
      finish();
    }
    return;
  }
  const url = new URL(request.url, 'http://localhost');
  try {
    const body = serve(url);
    const type = TYPES[path.extname(url.pathname)] ?? 'text/html';
    response.setHeader('content-type', `${type}; charset=utf-8`);
    response.end(body);
  } catch {
    response.statusCode = 404;
    response.end();
  }
});
server.listen(0, '127.0.0.1', () => {
  closeChrome = openInChrome(
    `http://127.0.0.1:${server.address().port}/`,
    // CI has no sound card. Contexts then run on a clock instead.
    '--disable-audio-output'
  );
  waitForResult();
});
