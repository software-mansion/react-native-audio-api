import { IConstantSourceNode } from '../../jsi-interfaces';
import { ConstantSourceOptions } from '../../types';
import AudioParam from '../param/AudioParam';
import AudioScheduledSourceNode from './AudioScheduledSourceNode';
import type BaseAudioContext from '../BaseAudioContext';

export default class ConstantSourceNode extends AudioScheduledSourceNode {
  get offset(): AudioParam {
    return this._offset;
  }

  private readonly _offset: AudioParam;

  constructor(context: BaseAudioContext, options?: ConstantSourceOptions) {
    const node: IConstantSourceNode = context.context.createConstantSource(
      options || {}
    );
    super(context, node, options);
    this._offset = new AudioParam(node.offset, context);
  }
}
