/**
 * Host of the dev server that served the JS bundle, which is usually the laptop
 * running the example's companion servers. Always null on NitroUI: the address
 * is known only to its dev client (`DevBundles.getServerURL()` in
 * `nitro-ui-dev`), which an app cannot depend on, so callers fall back to their
 * default host.
 */
export function metroHost(): string | null {
  return null;
}
