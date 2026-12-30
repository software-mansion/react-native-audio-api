/** Seconds of playing stored by one full-strength shake. */
const secondsPerWind = 5;
/**
 * Seconds of playing a fully wound spring holds: short, so a video clip catches
 * the slowdown.
 */
const springCapacity = 14;
/** The last seconds of the spring, over which the tune slows to a stop. */
const slowdownSeconds = 6;
/** How finely the changing speed is followed. */
const tickSeconds = 0.005;

export interface CylinderStep {
  /** Counts up for ever: the caller wraps it to the tune. */
  step: number;
  /** On the caller's clock. */
  time: number;
  speed: number;
}

/**
 * The spring and the cylinder it turns, without any audio. Times are in seconds
 * on whatever clock the caller passes.
 */
export class Mechanism {
  /** Seconds of playing left. */
  private energy = 0;
  private clock = 0;
  private step = 0;
  /** How far the cylinder has turned towards `step`, 0–1. */
  private progress = 1;

  constructor(
    /** The length of a step at full speed. */
    private readonly stepSeconds: number,
    private readonly isRest: (step: number) => boolean
  ) {}

  /** 0 is stopped, 1 is the tune's tempo. */
  get speed() {
    const slack = 1 - Math.min(1, this.energy / slowdownSeconds);
    return 1 - slack * slack;
  }

  get currentStep() {
    return this.step;
  }

  wind(strength: number) {
    const added = Math.min(1, Math.max(0, strength)) * secondsPerWind;
    if (added > 0 && this.energy === 0) {
      // A stopped box answers the shake with its next note, not with a rest.
      while (this.isRest(this.step)) this.step += 1;
      this.progress = 1;
    }
    // More than a full spring is only left after `playFor`.
    this.energy = Math.max(
      this.energy,
      Math.min(springCapacity, this.energy + added)
    );
  }

  windFully() {
    this.wind(1);
    this.energy = springCapacity;
  }

  /** Winds it to stop after this long, even if no spring could hold that. */
  playFor(seconds: number) {
    this.windFully();
    this.energy = seconds;
  }

  /**
   * Turns the cylinder up to `horizon` and returns the steps it reached. Time
   * before `now` that was never asked for is skipped, not caught up with.
   */
  turn(now: number, horizon: number) {
    const reached: CylinderStep[] = [];
    this.clock = Math.max(this.clock, now);
    while (this.energy > 0 && this.clock < horizon) {
      if (this.progress >= 1) {
        const { speed, step } = this;
        const late = ((this.progress - 1) * this.stepSeconds) / speed;
        reached.push({ step, time: Math.max(now, this.clock - late), speed });
        this.step += 1;
        this.progress -= 1;
      }
      this.progress += (this.speed * tickSeconds) / this.stepSeconds;
      this.energy = Math.max(0, this.energy - tickSeconds);
      this.clock += tickSeconds;
    }
    return reached;
  }
}
