// Compile-time only (not a Jest suite): `pnpm typecheck` fails when a value export exists
// on one platform entry point and not the other. Apps type-check against the native entry
// on every platform, so a native-only export would be `undefined` on web without any type
// error: give it a web stub that throws (see web-core/NotSupportedOnWeb.web.ts) instead.
import type * as NativeApi from '../src/api';
import type * as WebApi from '../src/api.web';

type NativeKeys = keyof typeof NativeApi;
type WebKeys = keyof typeof WebApi;

// Each record must stay empty: a key named in an error is an export missing on that platform.
export const missingOnWeb: Record<Exclude<NativeKeys, WebKeys>, never> = {};
export const missingOnNative: Record<Exclude<WebKeys, NativeKeys>, never> = {};
