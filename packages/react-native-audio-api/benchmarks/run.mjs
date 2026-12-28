import { fork, spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const require = createRequire(import.meta.url);
const { SECONDS, benchmarks, measure } = require('./benchmarks.js');

const SCRIPT = fileURLToPath(import.meta.url);
const ROUNDS = 6;
const RUNS_PER_ROUND = 3;
// Times that differ from the base or Chromium by more than this are marked. Shared CI runners are
// noisy, and marking unchanged code teaches people to ignore the marks.
const TIME_TOLERANCE = 0.1;
// A benchmark that differs more than this from Chromium isn't rendering the same audio.
const LOUDNESS_TOLERANCE = 0.02;
const CHROMIUM_TIMEOUT_MS = 10 * 60 * 1000;
const CHROME_PATH =
  process.env.CHROME_PATH ??
  (process.platform === 'darwin'
    ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
    : 'google-chrome');

// Given result files, prints them as one table instead of measuring.
const { values: args, positionals: resultFiles } = parseArgs({
  allowPositionals: true,
  options: {
    'baseline': { type: 'string' },
    'chromium': { type: 'boolean', default: false },
    'filter': { type: 'string', default: '' },
    'json-out': { type: 'string' },
    'markdown-out': { type: 'string' },
    'platform': { type: 'string', default: 'Time' },
    'worker': { type: 'string' },
  },
});

const names = Object.keys(benchmarks).filter((name) =>
  name.toLowerCase().includes(args.filter.toLowerCase())
);

async function runWorker(packageDir) {
  const { OfflineAudioContext } = require(
    path.resolve(packageDir, 'wpt_tests/index.js')
  );
  const results = {};
  for (const name of names) {
    results[name] = await measure(OfflineAudioContext, name, RUNS_PER_ROUND);
  }
  process.send(results, () => process.exit(0));
}

// One process per package and round: a process can load only one build of the native addon.
function measurePackage(packageDir) {
  return new Promise((resolve, reject) => {
    let results;
    fork(SCRIPT, ['--worker', packageDir, '--filter', args.filter])
      .on('message', (message) => (results = message))
      .on('error', reject)
      .on('exit', (code) =>
        results
          ? resolve(results)
          : reject(new Error(`Benchmarks of ${packageDir} exited with ${code}`))
      );
  });
}

// Runs index.html in headless Chrome, which posts its results back.
async function measureChromium() {
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'bench-chrome-'));
  const server = http.createServer();
  let chrome;
  let timer;
  try {
    return await new Promise((resolve, reject) => {
      server.on('request', (request, response) => {
        const { pathname } = new URL(request.url, 'http://localhost');
        if (pathname === '/results') {
          let body = '';
          request.on('data', (chunk) => (body += chunk));
          request.on('end', () => {
            response.end();
            const version = /Chrome\/(\d+)/.exec(request.headers['user-agent']);
            resolve({ version: version?.[1], results: JSON.parse(body) });
          });
        } else if (['/index.html', '/benchmarks.js'].includes(pathname)) {
          response.setHeader(
            'Content-Type',
            pathname.endsWith('.js') ? 'text/javascript' : 'text/html'
          );
          response.end(
            fs.readFileSync(path.join(path.dirname(SCRIPT), pathname))
          );
        } else {
          response.writeHead(404).end();
        }
      });
      server.listen(0, '127.0.0.1', () => {
        const query = new URLSearchParams({
          report: '1',
          runs: String(ROUNDS * RUNS_PER_ROUND),
          filter: args.filter,
        });
        chrome = spawn(
          CHROME_PATH,
          [
            '--headless=new',
            '--no-first-run',
            `--user-data-dir=${profile}`,
            `http://127.0.0.1:${server.address().port}/index.html?${query}`,
          ],
          { stdio: 'ignore' }
        );
        chrome.on('error', reject);
        chrome.on('exit', (code, signal) =>
          reject(new Error(`Chrome exited with ${code ?? signal}`))
        );
      });
      timer = setTimeout(
        () => reject(new Error('Chrome timed out')),
        CHROMIUM_TIMEOUT_MS
      );
    });
  } finally {
    clearTimeout(timer);
    server.close();
    server.closeAllConnections();
    // A killed process has a signalCode instead of an exitCode.
    if (chrome?.pid && chrome.exitCode === null && chrome.signalCode === null) {
      const exited = new Promise((resolve) => chrome.once('exit', resolve));
      chrome.kill();
      await exited;
    }
    fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
  }
}

async function measurePackages(packageDirs) {
  const measured = packageDirs.map(() =>
    Object.fromEntries(names.map((name) => [name, { time: Infinity }]))
  );
  for (let round = 0; round < ROUNDS; round++) {
    const order = packageDirs.map((_, index) => index);
    // Alternating who goes first cancels out a machine that slows down as it heats up.
    if (round % 2 === 1) {
      order.reverse();
    }
    for (const index of order) {
      const results = await measurePackage(packageDirs[index]);
      for (const name of names) {
        const { time, loudness } = results[name];
        measured[index][name] = {
          time: Math.min(time, measured[index][name].time),
          loudness,
        };
      }
    }
  }
  return measured;
}

async function measureAll() {
  if (names.length === 0) {
    throw new Error(`No benchmark matches "${args.filter}"`);
  }
  const current = path.resolve(path.dirname(SCRIPT), '..');
  const [ours, base] = await measurePackages(
    args.baseline ? [current, args.baseline] : [current]
  );
  const { model } = os.cpus()[0];
  const result = {
    platform: args.platform,
    // Node can't name most ARM CPUs on Linux.
    cpu: model === 'unknown' ? os.arch() : model,
    ours,
    base,
  };
  if (args.chromium) {
    try {
      result.chromium = await measureChromium();
    } catch (error) {
      // Our own timings are still worth reporting.
      result.chromiumError = error.message;
    }
  }
  return result;
}

const formatTime = (time) => `${time.toFixed(time < 100 ? 1 : 0)} ms`;

function markTime(time, reference) {
  const change = time / reference - 1;
  if (Math.abs(change) <= TIME_TOLERANCE) {
    return '';
  }
  return change > 0 ? '🔴 ' : '🟢 ';
}

function describeTime({ ours, base }, name) {
  const { time } = ours[name];
  if (!base) {
    return formatTime(time);
  }
  const before = base[name].time;
  return `${markTime(time, before)}${formatTime(time)} (${formatTime(before)})`;
}

// The mark rates our time, not Chromium's, and the platform where we do worst decides: 🟢 means that
// we are faster on all of them.
function describeChromiumTime(resultsWithChromium, name) {
  const worst = Math.max(
    ...resultsWithChromium.map(
      ({ ours, chromium }) => ours[name].time / chromium.results[name].time
    )
  );
  const times = resultsWithChromium.map(({ chromium }) =>
    formatTime(chromium.results[name].time)
  );
  return `${markTime(worst, 1)}${times.join(' / ')}`;
}

function describeLoudness(results, chromium, name) {
  const reference = chromium?.results[name].loudness;
  const wrong = results.filter(
    ({ ours }) =>
      Math.abs(ours[name].loudness / reference - 1) > LOUDNESS_TOLERANCE
  );
  if (wrong.length === 0) {
    return results[0].ours[name].loudness.toFixed(3);
  }
  const values = wrong.map(
    ({ platform, ours }) =>
      ours[name].loudness.toFixed(3) +
      (results.length > 1 ? ` on ${platform}` : '')
  );
  return `🔴 ${values.join(', ')} (Chromium ${reference.toFixed(3)})`;
}

function formatReport(results) {
  const withChromium = results.filter(({ chromium }) => chromium);
  const severalPlatforms = results.length > 1;
  const chromiumPlatforms = withChromium
    .map(({ platform }) => platform)
    .join(' / ');
  const header = [
    'Benchmark',
    ...results.map(({ platform }) => platform),
    ...(withChromium.length
      ? [`Chromium${severalPlatforms ? ` (${chromiumPlatforms})` : ''}`]
      : []),
    'Loudness',
  ];
  const rows = Object.keys(results[0].ours).map((name) => [
    name,
    ...results.map((result) => describeTime(result, name)),
    ...(withChromium.length ? [describeChromiumTime(withChromium, name)] : []),
    // Loudness doesn't depend on the machine, so any Chromium will do.
    describeLoudness(results, withChromium[0]?.chromium, name),
  ]);

  const notes = [
    `Fastest of ${ROUNDS * RUNS_PER_ROUND} offline renders of ${SECONDS} s of audio, on ` +
      `${results.map(({ platform, cpu }) => (results.length > 1 ? `${cpu} (${platform})` : cpu)).join(' and ')}. ` +
      `Lower is better.`,
  ];
  if (results.some(({ base }) => base)) {
    notes.push(
      `In parentheses: the base branch. 🔴 is more than ${TIME_TOLERANCE * 100}% slower than it, 🟢 more than ${TIME_TOLERANCE * 100}% faster.`
    );
  }
  if (withChromium.length) {
    const versions = new Set(
      withChromium.map(({ chromium }) => chromium.version)
    );
    notes.push(
      `Chromium ${[...versions].join(' and ')} ran on the same ${withChromium.length > 1 ? 'machines' : 'machine'}. ` +
        `In its column, 🟢 means we are more than ${TIME_TOLERANCE * 100}% faster than it${withChromium.length > 1 ? ' on both' : ''}, ` +
        `🔴 more than ${TIME_TOLERANCE * 100}% slower${withChromium.length > 1 ? ' on at least one' : ''}. ` +
        `In the last column, 🔴 marks a loudness (RMS) more than ${LOUDNESS_TOLERANCE * 100}% away from its.`
    );
  }
  for (const { platform, chromiumError } of results) {
    if (chromiumError) {
      notes.push(
        `Chromium didn't run${severalPlatforms ? ` on ${platform}` : ''}: ${chromiumError}.`
      );
    }
  }

  const table = [header, header.map(() => '---'), ...rows]
    .map((cells) => `| ${cells.join(' | ')} |`)
    .join('\n');
  return `## Benchmarks\n\n${table}\n\n${notes.join('\n')}\n`;
}

function writeFile(file, content) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, content);
}

async function main() {
  const results = resultFiles.length
    ? resultFiles.map((file) => JSON.parse(fs.readFileSync(file, 'utf8')))
    : [await measureAll()];
  const report = formatReport(results);
  console.log(report);
  if (args['json-out']) {
    writeFile(args['json-out'], JSON.stringify(results[0]));
  }
  if (args['markdown-out']) {
    writeFile(args['markdown-out'], report);
  }
}

await (args.worker ? runWorker(args.worker) : main());
