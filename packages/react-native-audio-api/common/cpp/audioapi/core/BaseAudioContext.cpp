#include <audioapi/audiodata/AudioArray.hpp>
#include <audioapi/audiodata/CircularArray.hpp>
#include <audioapi/core/BaseAudioContext.h>
#include <audioapi/core/destinations/AudioDestinationNode.h>
#include <audioapi/core/types/EnumParser.h>
#include <audioapi/core/utils/RenderQuantum.h>
#include <audioapi/decoding/AudioDecoding.h>
#include <audioapi/events/AudioEventProducer.h>
#include <audioapi/events/EventDispatcher.h>
#ifdef DEBUG
#include <audioapi/utils/AudioThreadAllocationGuard.h>
#endif
#include <memory>
#include <vector>

namespace audioapi {

namespace {

// One partitioned-convolution job per IR channel (at most 4) runs in parallel.
constexpr size_t CONVOLVER_THREAD_POOL_WORKER_COUNT = 4;
// Every convolver queues one tail per quantum; a refused tail is computed on the audio thread.
constexpr size_t CONVOLVER_THREAD_POOL_LOAD_BALANCER_QUEUE_SIZE = 128;
constexpr size_t CONVOLVER_THREAD_POOL_WORKER_QUEUE_SIZE = 128;

} // namespace

BaseAudioContext::BaseAudioContext(
    float sampleRate,
    const std::shared_ptr<EventDispatcher> &eventDispatcher)
    : state_(ContextState::SUSPENDED),
      sampleRate_(sampleRate),
      eventDispatcher_(eventDispatcher),
      audioEventProducer_(eventDispatcher->createAudioEventProducer()),
      stateChangeEvent_(eventDispatcher),
      audioEventScheduler_(AUDIO_SCHEDULER_CAPACITY),
      graph_(std::make_unique<graph::Graph>(AUDIO_SCHEDULER_CAPACITY)) {}

BaseAudioContext::~BaseAudioContext() {
  audioEventProducer_->release();
}

ContextState BaseAudioContext::getState() const {
  auto state = state_.load(std::memory_order_acquire);

  if (state == ContextState::CLOSED || isDriverRunning()) {
    return state;
  }

  return ContextState::SUSPENDED;
}

std::size_t BaseAudioContext::getCurrentSampleFrame() const {
  return currentSampleFrame_.load(std::memory_order_acquire);
}

double BaseAudioContext::getCurrentTime() const {
  return static_cast<double>(getCurrentSampleFrame()) / getSampleRate();
}

void BaseAudioContext::assignOnStateChangeCallbackId(uint64_t callbackId) {
  stateChangeEvent_.assignCallbackId(callbackId);
}

void BaseAudioContext::dispatchStateChange(ContextState state) {
  if (lastDispatchedState_.exchange(state, std::memory_order_acq_rel) == state) {
    return;
  }

  stateChangeEvent_.dispatch(
      StringPayload{.name = "state", .reason = enum_parser::contextStateToString(state)});
}

void BaseAudioContext::setState(ContextState state) {
  state_.store(state, std::memory_order_release);
}

std::shared_ptr<PeriodicWave> BaseAudioContext::createPeriodicWave(
    const std::vector<std::complex<float>> &complexData,
    bool disableNormalization,
    int length) const {
  return std::make_shared<PeriodicWave>(getSampleRate(), complexData, length, disableNormalization);
}

std::shared_ptr<PeriodicWave> BaseAudioContext::getBasicWaveForm(OscillatorType type) {
  switch (type) {
    case OscillatorType::SINE:
      if (cachedSineWave_ == nullptr) {
        cachedSineWave_ = std::make_shared<PeriodicWave>(getSampleRate(), type, false);
      }
      return cachedSineWave_;
    case OscillatorType::SQUARE:
      if (cachedSquareWave_ == nullptr) {
        cachedSquareWave_ = std::make_shared<PeriodicWave>(getSampleRate(), type, false);
      }
      return cachedSquareWave_;
    case OscillatorType::SAWTOOTH:
      if (cachedSawtoothWave_ == nullptr) {
        cachedSawtoothWave_ = std::make_shared<PeriodicWave>(getSampleRate(), type, false);
      }
      return cachedSawtoothWave_;
    case OscillatorType::TRIANGLE:
      if (cachedTriangleWave_ == nullptr) {
        cachedTriangleWave_ = std::make_shared<PeriodicWave>(getSampleRate(), type, false);
      }
      return cachedTriangleWave_;
    case OscillatorType::CUSTOM:
      throw std::invalid_argument("You can't get a custom wave form. You need to create it.");
      break;
  }
}

std::shared_ptr<graph::Graph> BaseAudioContext::getGraph() const {
  return {shared_from_this(), graph_.get()};
}

std::shared_ptr<EventDispatcher> BaseAudioContext::getEventDispatcher() const {
  return eventDispatcher_;
}

DisposerImpl<DISPOSER_PAYLOAD_SIZE> *BaseAudioContext::getDisposer() const {
  return graph_->getDisposer();
}

std::shared_ptr<ConvolverThreadPool> BaseAudioContext::getConvolverThreadPool() {
  if (convolverThreadPool_ == nullptr) {
    convolverThreadPool_ = std::make_shared<ConvolverThreadPool>(
        CONVOLVER_THREAD_POOL_WORKER_COUNT,
        CONVOLVER_THREAD_POOL_LOAD_BALANCER_QUEUE_SIZE,
        CONVOLVER_THREAD_POOL_WORKER_QUEUE_SIZE);
  }
  return convolverThreadPool_;
}

void BaseAudioContext::processGraph(DSPAudioBuffer *buffer, int numFrames) {
#ifdef DEBUG
  test::AudioThreadAllocationGuard::Scope guard;
#endif
  // ongoing modifications of node's properties in graph (f.e. setting param's automation event)
  processAudioEvents();
  // events mutating graph (f.e. connect/disconnect nodes) are processed in the graph itself
  graph_->processEvents();
  // sorting, deleting, and deciding which to process
  graph_->process();
  // Every node is handed the same quantum; the frame counter advances only once all of them
  // have rendered.
  const RenderQuantum quantum{
      .startFrame = getCurrentSampleFrame(),
      .startTime = getCurrentTime(),
      .frames = numFrames,
      .disposer = getDisposer()};
  // nodes left out of this quantum still get to see the clock (unpulled sources finish)
  graph_->advanceUnpulledNodes(quantum);

  buffer->zero(0, numFrames);
  for (auto &&[node, inputs] : graph_->iter()) {
    node.process(quantum, inputs);

    if (node.isContextOutput()) {
      buffer->sum(*node.asAudioNode()->getOutputBuffer(), 0, 0, numFrames);
    }
  }
  // A node breaking a cycle rendered ahead of its inputs, which exist only now.
  for (auto &&[node, inputs] : graph_->iterCycleBreaking()) {
    node.processAfterGraph(quantum, inputs);
  }

  currentSampleFrame_.fetch_add(numFrames, std::memory_order_release);
#ifdef DEBUG
  if (!guard.clean()) {
    // printf("Allocations on audio thread detected!\n");
  }
#endif
}

} // namespace audioapi
