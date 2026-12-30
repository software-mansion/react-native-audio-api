import AudioNode from '../AudioNode.web';
import { EventEmptyType } from '../../events/types';
import { assertCanStart, assertCanStop } from '../../utils/validation';

export default class AudioScheduledSourceNode extends AudioNode {
  protected hasBeenStarted: boolean = false;
  private onendedCallback?: (event: EventEmptyType) => void;

  public start(when: number = 0): void {
    assertCanStart(this.hasBeenStarted, when);

    this.hasBeenStarted = true;
    (this.node as globalThis.AudioScheduledSourceNode).start(when);
  }

  public stop(when: number = 0): void {
    assertCanStop(this.hasBeenStarted, when);

    (this.node as globalThis.AudioScheduledSourceNode).stop(when);
  }

  public get onended(): ((event: EventEmptyType) => void) | undefined {
    return this.onendedCallback;
  }

  public set onended(callback: (event: EventEmptyType) => void | null) {
    (this.node as globalThis.AudioScheduledSourceNode).onended = callback;
    this.onendedCallback = callback;
  }

  /** @internal As on native, for `ended`. */
  public addEventListener(type: string, listener: EventListener): void {
    this.node.addEventListener(type, listener);
  }

  /** @internal Counterpart of `addEventListener`. */
  public removeEventListener(type: string, listener: EventListener): void {
    this.node.removeEventListener(type, listener);
  }
}
