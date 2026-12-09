# apps/

`fabric-example` is a thin RN shell; all app code lives in `common-app/src` (edit there). Screens
are registered in `examples/index.ts`, `demos/index.ts` and `other/index.ts`; the `ExampleKey`,
`DemoKey` and `AppIconName` types make tsc reject an unknown key or icon, but not a key missing
from the arrays, which `RootStack` builds screens from: check the array entry yourself.

## Audio in demos

- Load buffers with `useDecodedAudio` (`utils/audio.ts`): it drops decodes that finish after
  unmount. A hand-rolled load needs a cancelled flag.
- Disconnect nodes when playback stops: the engine frees a node only after GC, no inputs and
  ended. Use the no-argument `disconnect()`. `onended` is reliable; clear it before a manual stop.
- Schedule voices in a rolling ~1 s window and disconnect each after its stop time; never create
  a whole song's nodes up front.
- Never assign `param.value` per animation frame (audible buzz); glide with `setTargetAtTime`.
- Compare JS timestamps with `FrameInfo.timestamp`, never a worklet's `performance.now()`.
- `singletons/` holds the context and recorder shared with the Recorder demo: clean up only what
  your screen started.
- Recording interruptions: don't call `Recorder.pause()` on "began" (the engine retries on its
  own and the recorder already reads as paused); unfreeze the UI only on "ended".

## UI

- A screen with params gets its own `RootStackParamList` entry; read them with `useRoute('Name')`
  (`useRoute<T>()` resolves params to `object`).
- iOS: `MainTabs` keeps an empty transparent header (`title: ''`), not `headerShown: false`, so a
  back-swipe doesn't slide the tab bar out. Screens with horizontal swipes set
  `fullScreenGestureEnabled: false`.
- Native tabs report a bar height of 0; `TabScreen` uses the experimental `SafeAreaView` with
  `insetType="interface"` on Android.
- `LiquidGlassView` stops rendering under animated or zero opacity: switch the effect off and fade
  the contents instead.
- Icons are vendored Lucide SVGs; take new ones from `lucide-static` ≥ 1.68.0.
- `testID` is the accessibility id on iOS and the view tag on Android.

## Tooling

- `common-app` type-checks against the built `lib/typescript` of the library and worklets
  packages: rebuild both after switching branches, or tsc checks a stale API.
- `common-app` uses bundler module resolution: NodeNext turns Reanimated exports into `any`,
  hidden by `skipLibCheck`.
- Metro's `resolveRequest` redirects `@babel/runtime/*` to the app: don't add `@babel/runtime` to
  the root or to packages. A new workspace package goes in `workspacePackages` in
  `fabric-example/metro.config.js`.
