#pragma once

#include <audioapi/events/AudioEventSink.h>
#include <audioapi/events/IAudioEventHandlerRegistry.h>
#include "audioapi/utils/Macros.h"

#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>

namespace audioapi {

class AudioClients;

/// @brief What a client keeps from `AudioClients::attach` while it uses the library; dropping it
/// detaches the client. Keeps the `AudioClients` alive.
class AudioClientLease {
 public:
  DELETE_COPY_AND_MOVE(AudioClientLease);
  ~AudioClientLease();

  /// @brief Lets the client act on the app-wide components while the returned lock is held: no
  /// cleanup and no newer client starts until it is released. Never attach or release while
  /// holding it.
  /// @return A held lock while this client is the current one; an empty one once a newer client
  /// attached or this lease was released.
  [[nodiscard]] std::shared_lock<std::shared_mutex> lockIfCurrent() const;

  /// @brief Detaches the client now, as dropping the lease would; `lockIfCurrent` returns an empty
  /// lock after it.
  void release();

 private:
  friend class AudioClients;
  explicit AudioClientLease(std::shared_ptr<AudioClients> clients);

  std::shared_ptr<AudioClients> clients_;
};

/// @brief Decides which client the app-wide components serve and when they are cleaned up.
///
/// A client (a JS runtime in React Native) `attach`es and keeps the lease while it uses the
/// library; the newest lease is current and gets the components' broadcasts. `cleanup` runs when
/// the current lease is dropped, or when a new client attaches while one still is (an iOS reload
/// installs the new runtime before tearing down the old one), so every client starts on idle
/// components; dropping an older lease does nothing. A client acts on the components only while it
/// holds its lease's `lockIfCurrent`, which the cleanup and the change of client wait for, so a
/// replaced client never touches what the next one uses. Never call it from the main thread:
/// `cleanup` runs under its lock and may wait for the main thread. Create it with
/// `std::make_shared`: its leases share its ownership.
class AudioClients final : public AudioEventSink,
                           public std::enable_shared_from_this<AudioClients> {
 public:
  /// @brief The process's clients, which `AudioAPIRuntime` attaches each runtime to and the app's
  /// components broadcast through. Each platform defines it with `forPlatform`
  /// (`ios/system/IOSAudioSystem.mm`, Android's `AndroidAudioSystem.cpp`). The components and
  /// every lease share its ownership, so its destruction at exit leaves them a working sink.
  static const std::shared_ptr<AudioClients> &shared();

  /// @brief Clients whose cleanup stops the recording, so its file is finished while the
  /// components still run, then runs @p cleanupComponents. Never touches the components: their
  /// one-time init may call `shared()`.
  static std::shared_ptr<AudioClients> forPlatform(std::function<void()> cleanupComponents);

  /// @param cleanup stops what a client left running in the app-wide components.
  explicit AudioClients(std::function<void()> cleanup);

  /// @brief Makes the client that owns @p eventRegistry the current one, cleaning up after the
  /// previous one if it is still attached: the app-wide components' events go to @p eventRegistry
  /// from now on.
  /// @return The lease the client keeps while it uses the library.
  [[nodiscard]] std::unique_ptr<AudioClientLease> attach(
      std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry);

  /// @brief Broadcasts to the current client's event registry; dropped while none is attached.
  bool broadcastEvent(AudioEvent eventName, AudioEventPayload &&payload) noexcept override;

 private:
  friend class AudioClientLease;

  std::shared_lock<std::shared_mutex> lockIfCurrent(const AudioClientLease &lease);
  void release(const AudioClientLease &lease);
  /// Runs under `mutex_`, held exclusively, with a current lease.
  void cleanUpAfterCurrentClient();
  void setEventRegistry(std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry);

  std::function<void()> cleanup_;
  /// Shared by the current client's calls; exclusive around `cleanup_` and the change of client.
  std::shared_mutex mutex_;
  /// Null while no client is attached; its lease clears it before it is destroyed.
  const AudioClientLease *currentLease_ = nullptr;

  /// Its own lock, not `mutex_`: `cleanup_` waits for the main thread, which may broadcast.
  std::mutex eventRegistryMutex_;
  /// The current client's; null while none is attached.
  std::shared_ptr<IAudioEventHandlerRegistry> eventRegistry_;
};

} // namespace audioapi
