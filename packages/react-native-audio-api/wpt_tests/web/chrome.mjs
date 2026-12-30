import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';

const CHROME =
  process.env.CHROME ??
  (process.platform === 'darwin'
    ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
    : 'google-chrome');

// Opens `url` in a Chrome without a window. Returns a function that closes it.
export function openInChrome(url, ...flags) {
  const profile = mkdtempSync(path.join(tmpdir(), 'rnaa-web-tests-'));
  const chrome = spawn(
    CHROME,
    [
      '--headless=new',
      '--autoplay-policy=no-user-gesture-required',
      '--no-first-run',
      `--user-data-dir=${profile}`,
      ...flags,
      url,
    ],
    { stdio: 'ignore' }
  );
  const kill = () => chrome.kill();
  process.on('exit', kill);
  for (const signal of ['SIGINT', 'SIGTERM']) {
    process.on(signal, () => process.exit(1));
  }
  return () => {
    chrome.once('exit', () =>
      rmSync(profile, { recursive: true, force: true, maxRetries: 5 })
    );
    kill();
  };
}
