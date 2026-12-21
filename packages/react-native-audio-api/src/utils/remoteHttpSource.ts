import { NotSupportedError } from '../errors';
import { isFfmpegEnabled } from './flags';

export function isRemoteHttpUrl(path: string): boolean {
  return path.startsWith('http://') || path.startsWith('https://');
}

function isHlsPlaylistUrl(path: string): boolean {
  return path.split('?')[0].toLowerCase().includes('.m3u8');
}

/** Detect whether the server supports HTTP byte ranges (HEAD, then Range probe). */
async function detectHttpByteRanges(
  url: string,
  headers?: Record<string, string>,
  signal?: AbortSignal
): Promise<boolean> {
  try {
    const headResponse = await fetch(url, { method: 'HEAD', headers, signal });
    const acceptRanges = headResponse.headers
      .get('Accept-Ranges')
      ?.toLowerCase();
    if (acceptRanges === 'bytes') {
      return true;
    }
    // HEAD succeeded but didn't confirm ranges (or wasn't ok) — some servers
    // (e.g. several Icecast/Shoutcast configurations) omit Accept-Ranges from
    // HEAD while still honoring a Range GET, so don't conclude "unsupported"
    // without trying that too.
  } catch {
    // HEAD may be blocked or unsupported — fall through to a Range GET probe.
  }

  try {
    const rangeResponse = await fetch(url, {
      headers: { ...headers, Range: 'bytes=0-0' },
      signal,
    });

    if (rangeResponse.status === 206) {
      return true;
    }

    // Server ignored Range and returned the full resource.
    if (rangeResponse.status === 200) {
      return false;
    }
  } catch {
    return false;
  }

  return false;
}

async function downloadRemoteHttpSource(
  url: string,
  headers?: Record<string, string>,
  signal?: AbortSignal
): Promise<ArrayBuffer> {
  const response = await fetch(url, { headers, signal });
  if (!response.ok) {
    throw new Error(`Failed to download remote audio (${response.status}).`);
  }

  return response.arrayBuffer();
}

/**
 * Stream via native URL when FFmpeg is enabled and byte ranges work (or HLS);
 * otherwise download fully so OS / miniaudio can decode without FFmpeg.
 */
export async function loadRemoteHttpSource(
  url: string,
  headers?: Record<string, string>,
  forceDownload = false,
  signal?: AbortSignal
): Promise<ArrayBuffer | string> {
  if (isHlsPlaylistUrl(url)) {
    if (!isFfmpegEnabled()) {
      throw new NotSupportedError(
        'HLS (.m3u8) playback requires FFmpeg, which is not enabled in this build. See the "Optional prebuilt libraries" docs to enable it.'
      );
    }
    return url;
  }

  if (!isFfmpegEnabled() || forceDownload) {
    return downloadRemoteHttpSource(url, headers, signal);
  }

  const hasByteRanges = await detectHttpByteRanges(url, headers, signal);
  if (hasByteRanges) {
    return url;
  }

  return downloadRemoteHttpSource(url, headers, signal);
}
