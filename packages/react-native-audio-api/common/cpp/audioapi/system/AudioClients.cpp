#include <audioapi/core/inputs/ActiveRecorderHandle.h>
#include <audioapi/core/inputs/RecordingSessionManager.h>
#include <audioapi/system/AudioClients.h>

#include <memory>
#include <utility>

namespace audioapi {

AudioClientLease::AudioClientLease(std::shared_ptr<AudioClients> clients)
    : clients_(std::move(clients)) {}

AudioClientLease::~AudioClientLease() {
  release();
}

std::shared_lock<std::shared_mutex> AudioClientLease::lockIfCurrent() const {
  return clients_->lockIfCurrent(*this);
}

void AudioClientLease::release() {
  clients_->release(*this);
}

std::shared_ptr<AudioClients> AudioClients::forPlatform(std::function<void()> cleanupComponents) {
  // Holds the recording session itself rather than reaching `ActiveRecorderHandle::global()`, a
  // static that exit destroys before a late cleanup could run.
  return std::make_shared<AudioClients>([recordingSession = RecordingSessionManager::global(),
                                         cleanupComponents = std::move(cleanupComponents)] {
    (void)ActiveRecorderHandle(recordingSession).stopAndReturnInfo();
    cleanupComponents();
  });
}

AudioClients::AudioClients(std::function<void()> cleanup) : cleanup_(std::move(cleanup)) {}

std::unique_ptr<AudioClientLease> AudioClients::attach(
    std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry) {
  std::unique_lock lock(mutex_);
  if (currentLease_ != nullptr) {
    // The previous client is going away (reload can install the new runtime before it tears
    // the old one down): the new one starts on idle components, as after a fresh launch.
    cleanUpAfterCurrentClient();
  }
  auto lease = std::unique_ptr<AudioClientLease>(new AudioClientLease(shared_from_this()));
  currentLease_ = lease.get();
  setEventRegistry(std::move(eventRegistry));
  return lease;
}

bool AudioClients::broadcastEvent(AudioEvent eventName, AudioEventPayload &&payload) noexcept {
  std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry;
  {
    std::scoped_lock lock(eventRegistryMutex_);
    eventRegistry = eventRegistry_;
  }
  return eventRegistry != nullptr && eventRegistry->broadcastEvent(eventName, std::move(payload));
}

void AudioClients::setEventRegistry(std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry) {
  std::scoped_lock lock(eventRegistryMutex_);
  eventRegistry_ = std::move(eventRegistry);
}

std::shared_lock<std::shared_mutex> AudioClients::lockIfCurrent(const AudioClientLease &lease) {
  std::shared_lock lock(mutex_);
  if (&lease != currentLease_) {
    lock.unlock();
  }
  return lock;
}

void AudioClients::release(const AudioClientLease &lease) {
  // Held through `cleanup_`, so a client attaching meanwhile waits until the components are
  // idle and never has them stopped underneath it.
  std::unique_lock lock(mutex_);
  if (&lease == currentLease_) {
    cleanUpAfterCurrentClient();
  }
}

void AudioClients::cleanUpAfterCurrentClient() {
  setEventRegistry(nullptr);
  cleanup_();
  currentLease_ = nullptr;
}

} // namespace audioapi
