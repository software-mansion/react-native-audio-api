/**
 * A walk through everything in the globe that takes 26 seconds, for recording
 * video: no hand moves the camera this evenly, or fires rockets on the beat.
 */
export interface TourActions {
  shake: () => void;
  stepInside: () => void;
  /** Winds the music box to play for this long. */
  playFor: (seconds: number) => void;
  look: (angle: number) => void;
  enterHouse: () => void;
  turnHead: (angle: number) => void;
  /** Walks out backwards, to this angle of the village. */
  leaveHouse: (angle: number) => void;
  ringBell: () => void;
  /** Seconds from now until the first quarter note that is at least this far away. */
  untilBeat: (seconds: number) => number;
  launch: (burstsIn: number, place: { x: number; y: number }) => void;
}

/** Seconds of the tour, and an angle. */
type Key = readonly [at: number, angle: number];

/** The tune slows down over the last seconds of the tour and stops after it. */
export const tourSeconds = 31;
const stepsInsideAt = 3.2;
const leavesHouseAt = 15.6;
const churchAngle = -0.1;
const wayToHouse: Key[] = [
  [6.7, 0.385],
  [10, -1],
];
const lookAroundHouse: Key[] = [
  [13.4, 0],
  [14.3, 0.42],
  [leavesHouseAt, -0.3],
];
const finale: Key[] = [
  [20.9, churchAngle],
  [23.8, -0.47],
];

const firstBurstAt = 19.8;
const climbSeconds = 1.2;
/** An eighth note at the tune's tempo. */
const eighth = 30 / 176;
/** Eighth notes after the first burst, and where in the view: 0–1 from the top left. */
const rockets = [
  [0, 0.24, 0.17],
  [4, 0.78, 0.14],
  [8, 0.5, 0.2],
  [10, 0.84, 0.25],
  [12, 0.18, 0.24],
  [16, 0.66, 0.12],
  [20, 0.3, 0.13],
  [24, 0.8, 0.2],
  [26, 0.46, 0.15],
  [28, 0.2, 0.2],
  [30, 0.72, 0.17],
  [32, 0.48, 0.12],
] as const;

/** Where a smooth move through the keys is, or null before and after it. */
function follow(keys: Key[], at: number) {
  const next = keys.findIndex(([time]) => time > at);
  if (next < 1) return null;
  const [[from, a], [to, b]] = [keys[next - 1], keys[next]];
  const way = (at - from) / (to - from);
  return a + (b - a) * way * way * (3 - 2 * way);
}

/** Returns what plays the tour: call it with the time, many times a second. */
export function planTour(actions: TourActions) {
  /** When the first rocket bursts: on a beat, which is only known by then. */
  let finaleAt = 0;
  const cues: [at: number, act: (at: number) => void][] = [
    [1, actions.shake],
    [1.3, actions.shake],
    [1.6, actions.shake],
    [
      stepsInsideAt,
      () => {
        actions.stepInside();
        actions.playFor(tourSeconds - stepsInsideAt);
      },
    ],
    [10.1, actions.enterHouse],
    [leavesHouseAt, () => actions.leaveHouse(churchAngle)],
    [18.35, actions.ringBell],
    [
      firstBurstAt - climbSeconds - 0.3,
      (at) => {
        finaleAt = at + actions.untilBeat(firstBurstAt - at);
      },
    ],
    ...rockets.map(([eighths, x, y]): (typeof cues)[number] => [
      firstBurstAt - climbSeconds + eighths * eighth,
      (at) => actions.launch(finaleAt + eighths * eighth - at, { x, y }),
    ]),
  ];
  return (at: number) => {
    while (cues.length > 0 && cues[0][0] <= at) cues.shift()![1](at);
    const angle = follow(wayToHouse, at) ?? follow(finale, at);
    if (angle !== null) actions.look(angle);
    const head = follow(lookAroundHouse, at);
    if (head !== null) actions.turnHead(head);
  };
}
