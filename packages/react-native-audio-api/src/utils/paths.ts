export function isRemoteSource(url: string): boolean {
  return url.startsWith('http://') || url.startsWith('https://');
}

/**
 * The path of the file a local source names. A `file://` URI is
 * percent-encoded, a bare path is not: `%20` in one is part of the file name.
 */
export function resolveLocalFilePath(stringSource: string): string {
  if (!stringSource.startsWith('file://')) {
    return stringSource;
  }

  // Each run of %XX escapes is decoded on its own, so a stray '%' (as in "100%.wav") or an
  // invalid sequence stays as written instead of leaving the whole path encoded.
  return stringSource
    .slice('file://'.length)
    .replace(/(?:%[0-9A-Fa-f]{2})+/g, (escapes) => {
      try {
        return decodeURIComponent(escapes);
      } catch {
        return escapes;
      }
    });
}

export function isBase64Source(data: string): boolean {
  return data.startsWith('data:audio/') && data.includes(';base64,');
}

export function isDataBlobString(data: string): boolean {
  return data.startsWith('blob:');
}
