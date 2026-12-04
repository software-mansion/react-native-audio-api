#include "MyProcessorNode.h"

namespace audioapi {
MyProcessorNode::MyProcessorNode(const std::shared_ptr<BaseAudioContext> &context)
    : AudioNode(context->getSampleRate()) {}

void MyProcessorNode::processNode(const RenderQuantum &quantum) {
  // put your processing logic here
}
} // namespace audioapi
