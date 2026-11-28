/* eslint-disable @typescript-eslint/no-explicit-any */
declare global {
  // eslint-disable-next-line no-var
  var createWorkletNode:
    | ((
        audioContext: unknown,
        shareableWorklet: unknown,
        domain: import('./types').WorkletNodeDomain,
        bufferLength: number,
        smoothingTimeConstant: number,
        uiRuntimeHolder: unknown,
        uiSchedulerHolder: unknown
      ) => any)
    | undefined;

  // eslint-disable-next-line no-var
  var createRecorderWorklet:
    | ((
        shareableWorklet: unknown,
        domain: import('./types').WorkletNodeDomain,
        bufferLength: number,
        smoothingTimeConstant: number,
        uiRuntimeHolder: unknown,
        uiSchedulerHolder: unknown
      ) => any)
    | undefined;

  // eslint-disable-next-line no-var
  var createWorkletSourceNode:
    | ((
        audioContext: unknown,
        shareableWorklet: unknown,
        audioRuntime: unknown
      ) => any)
    | undefined;

  // eslint-disable-next-line no-var
  var createWorkletProcessingNode:
    | ((
        audioContext: unknown,
        shareableWorklet: unknown,
        audioRuntime: unknown
      ) => any)
    | undefined;
}
/* eslint-enable @typescript-eslint/no-explicit-any */

export {};
