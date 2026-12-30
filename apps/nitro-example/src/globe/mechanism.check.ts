// Checks the spring's timing: `bun src/globe/mechanism.check.ts`. Silent when all is well.
import { Mechanism } from './mechanism';
import type { CylinderStep } from './mechanism';

function check(isTrue: boolean, what: string) {
  if (!isTrue) throw new Error(what);
}

const stepSeconds = 0.17;

/** Runs the way the music box does: a short look-ahead, called every 60 ms. */
function run(box: Mechanism, from: number, seconds: number) {
  const steps: CylinderStep[] = [];
  for (let now = from; now < from + seconds; now += 0.06) {
    steps.push(...box.turn(now, now + 0.2));
  }
  return steps;
}

const box = new Mechanism(stepSeconds, (step) => step % 2 === 1);
check(run(box, 0, 1).length === 0, 'an unwound box is silent');

for (let shake = 0; shake < 10; shake++) box.wind(1);
const steps = run(box, 10, 30);
const gaps = steps.slice(1).map(({ time }, i) => time - steps[i].time);
const played = steps[steps.length - 1].time - 10;

check(steps[0].step === 0 && steps[0].time === 10, 'winding plays at once');
check(
  steps.every(({ step }, i) => step === i),
  'no step is lost or repeated'
);
check(
  gaps.slice(0, 45).every((gap) => Math.abs(gap - stepSeconds) < 1e-6),
  'a wound box keeps the tempo'
);
check(
  gaps.slice(50).every((gap, i) => gap > gaps[49 + i]),
  'it only slows down'
);
check(played > 12 && played <= 14, `a full wind lasts about 14 s: ${played}`);
check(box.speed === 0, 'it stops');

const next = box.currentStep;
box.wind(0.5);
const [resumed] = box.turn(50, 50.2);
check(resumed.time === 50, 'it resumes at once');
check(
  resumed.step === next + (next % 2),
  'it resumes from the next note, past a rest'
);

box.playFor(30);
box.wind(1);
const long = run(box, 100, 40);
check(
  Math.abs(long[long.length - 1].time - 130) < 1,
  'it plays for as long as asked, and a shake does not shorten that'
);

box.wind(1);
const [late] = box.turn(160, 160.5);
check(late.time >= 160, 'a stalled timer never schedules in the past');
