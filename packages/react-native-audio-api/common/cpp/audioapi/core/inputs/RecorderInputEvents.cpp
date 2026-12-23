#include <audioapi/core/inputs/RecorderInputEvents.h>

#include <audioapi/core/inputs/AudioRecorder.h>

#include <memory>
#include <string>

namespace audioapi {

void RecorderInputEvents::formatChanged() const {
  if (auto recorder = recorder_.lock()) {
    recorder->onInputFormatChanged(openedGeneration_);
  }
}

void RecorderInputEvents::lost() const {
  if (auto recorder = recorder_.lock()) {
    (void)recorder->rerouteInput(openedGeneration_);
  }
}

void RecorderInputEvents::error(const std::string &message) const {
  if (auto recorder = recorder_.lock()) {
    recorder->onInputError(openedGeneration_, message);
  }
}

} // namespace audioapi
