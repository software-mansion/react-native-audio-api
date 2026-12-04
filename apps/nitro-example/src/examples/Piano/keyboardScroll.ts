type OffsetListener = (offset: number) => void;

/** Seconds an animated scroll takes to cover about two thirds of its way. */
const glideTime = 0.09;
const arrivalDistance = 0.5;

/**
 * Where the keyboard is scrolled to, in keyboard content coordinates. NitroUI's
 * `ScrollView` neither reports nor accepts a scroll offset, so the keyboard is
 * a wide view translated by this offset, and everything that follows it (the
 * overview's window, the falling notes, the octave label) listens here.
 */
export class KeyboardScroll {
  private current = 0;
  private glideFrame = 0;
  private readonly listeners = new Set<OffsetListener>();

  get offset() {
    return this.current;
  }

  jumpTo(offset: number) {
    this.stopGlide();
    this.moveTo(offset);
  }

  glideTo(target: number) {
    this.stopGlide();
    let previousTimestamp: number | null = null;

    const step = (timestamp: number) => {
      const frameSeconds =
        (timestamp - (previousTimestamp ?? timestamp)) / 1000;
      previousTimestamp = timestamp;

      const next =
        this.current +
        (target - this.current) * (1 - Math.exp(-frameSeconds / glideTime));
      if (Math.abs(target - next) < arrivalDistance) {
        this.glideFrame = 0;
        this.moveTo(target);
        return;
      }

      this.moveTo(next);
      this.glideFrame = requestAnimationFrame(step);
    };
    this.glideFrame = requestAnimationFrame(step);
  }

  /** Calls `listener` with the current offset and again on every change. */
  subscribe(listener: OffsetListener) {
    this.listeners.add(listener);
    listener(this.current);
    return () => {
      this.listeners.delete(listener);
    };
  }

  stopGlide() {
    if (this.glideFrame !== 0) {
      cancelAnimationFrame(this.glideFrame);
      this.glideFrame = 0;
    }
  }

  private moveTo(offset: number) {
    this.current = offset;
    this.listeners.forEach((listener) => listener(offset));
  }
}
