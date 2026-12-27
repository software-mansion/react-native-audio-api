import { fork, spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const require = createRequire(import.meta.url);
const { SECONDS, benchmarks, measure, median } = require('./benchmarks.js');

const SCRIPT = fileURLToPath(import.meta.url);
const ROUNDS = 5;
const RUNS_PER_ROUND = 3;
// Differences below this are reported as no change.
const NOISE = 0.05;
// A benchmark that differs more than this from Chromium isn't rendering the same audio.
const LOUDNESS_TOLERANCE = 0.02;
const CHROMIUM_TIMEOUT_MS = 10 * 60 * 1000;
const CHROME_PATH =
  process.env.CHROME_PATH ??
  (process.platform === 'darwin'
    ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
    : 'google-chrome');

const { values: args } = parseArgs({
  options: {
    'baseline': { type: 'string' },
    'chromium': { type: 'boolean', default: false },
    'filter': { type: 'string', default: '' },
    'markdown-out': { type: 'string' },
    'title': { type: 'string', default: 'Benchmarks' },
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
        chrome.on('exit', (code) =>
          reject(new Error(`Chrome exited with ${code}`))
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
    if (chrome?.pid && chrome.exitCode === null) {
      const exited = new Promise((resolve) => chrome.once('exit', resolve));
      chrome.kill();
      await exited;
    }
    fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
  }
}

async function measurePackages(packageDirs) {
  const measured = packageDirs.map(() =>
    Object.fromEntries(names.map((name) => [name, { times: [] }]))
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
        const { times, loudness } = results[name];
        measured[index][name].times.push(...times);
        measured[index][name].loudness = loudness;
      }
    }
  }
  return measured.map((byName) =>
    names.map((name) => ({
      time: median(byName[name].times),
      loudness: byName[name].loudness,
    }))
  );
}

function describeChange(before, after) {
  if (Math.abs(after / before - 1) < NOISE) {
    return 'no change';
  }
  return after < before
    ? `${(before / after).toFixed(2)}x faster`
    : `${(after / before).toFixed(2)}x slower`;
}

function describeLoudness(ours, chromium) {
  const loudness = ours.toFixed(3);
  return chromium === undefined ||
    Math.abs(ours / chromium - 1) <= LOUDNESS_TOLERANCE
    ? loudness
    : `🔴 ${loudness} (Chromium ${chromium.toFixed(3)})`;
}

function formatTable(header, rows) {
  return [header, header.map(() => '---'), ...rows]
    .map((cells) => `| ${cells.join(' | ')} |`)
    .join('\n');
}

async function main() {
  if (names.length === 0) {
    throw new Error(`No benchmark matches "${args.filter}"`);
  }
  const current = path.resolve(path.dirname(SCRIPT), '..');
  const ms = (time) => `${time.toFixed(1)} ms`;
  const packageDirs = args.baseline ? [args.baseline, current] : [current];
  const measured = await measurePackages(packageDirs);
  const ours = measured.at(-1);
  const base = args.baseline ? measured[0] : undefined;

  let chromium;
  let chromiumNote = '';
  if (args.chromium) {
    try {
      chromium = await measureChromium();
      chromiumNote =
        ` Chromium is version ${chromium.version}; 🔴 marks audio whose loudness (RMS) differs ` +
        `from it by more than ${LOUDNESS_TOLERANCE * 100}%.`;
    } catch (error) {
      // Our own timings are still worth reporting.
      chromiumNote = ` Chromium didn't run: ${error.message}.`;
    }
  }

  const table = formatTable(
    [
      'Benchmark',
      ...(base ? ['Base', 'This branch', 'Change'] : ['Time']),
      ...(chromium ? ['Chromium'] : []),
      'Loudness',
    ],
    names.map((name, i) => {
      const reference = chromium?.results[name];
      return [
        name,
        ...(base ? [ms(base[i].time)] : []),
        ms(ours[i].time),
        ...(base ? [describeChange(base[i].time, ours[i].time)] : []),
        ...(reference ? [ms(reference.time)] : []),
        describeLoudness(ours[i].loudness, reference?.loudness),
      ];
    })
  );

  const { model } = os.cpus()[0];
  // Node can't name most ARM CPUs on Linux.
  const cpu = model === 'unknown' ? os.arch() : model;
  const report = [
    `## ${args.title}`,
    '',
    table,
    '',
    `Offline render of ${SECONDS} s of audio on ${cpu}, median of ` +
      `${ROUNDS * RUNS_PER_ROUND} runs. Lower is better.${chromiumNote}`,
    '',
  ].join('\n');
  console.log(report);
  if (args['markdown-out']) {
    fs.mkdirSync(path.dirname(args['markdown-out']), { recursive: true });
    fs.writeFileSync(args['markdown-out'], report);
  }
}

await (args.worker ? runWorker(args.worker) : main());
