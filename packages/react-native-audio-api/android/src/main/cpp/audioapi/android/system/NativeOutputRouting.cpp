#include <audioapi/android/system/NativeOutputRouting.h>

#include <audioapi/android/core/AndroidAudioPlayer.h>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace audioapi {

std::atomic<int32_t> NativeOutputRouting::pinnedOutputDevice_{kSystemDefaultDeviceId};
std::mutex NativeOutputRouting::playersMutex_;
std::vector<std::weak_ptr<AndroidAudioPlayer>> NativeOutputRouting::players_;

void NativeOutputRouting::registerNatives() {
  javaClassStatic()->registerNatives({
      makeNativeMethod("storePinnedOutputDevice", NativeOutputRouting::storePinnedOutputDevice),
      makeNativeMethod("followPinnedOutputDevice", NativeOutputRouting::followPinnedOutputDevice),
  });
}

int32_t NativeOutputRouting::pinnedOutputDevice() {
  return pinnedOutputDevice_.load(std::memory_order_acquire);
}

void NativeOutputRouting::registerPlayer(const std::shared_ptr<AndroidAudioPlayer> &player) {
  std::scoped_lock lock(playersMutex_);
  pruneExpiredPlayersLocked();
  players_.push_back(player);
}

void NativeOutputRouting::storePinnedOutputDevice(
    jni::alias_ref<jni::JClass> /*clazz*/,
    jint deviceId) {
  pinnedOutputDevice_.store(static_cast<int32_t>(deviceId), std::memory_order_release);
}

void NativeOutputRouting::followPinnedOutputDevice(jni::alias_ref<jni::JClass> /*clazz*/) {
  std::vector<std::shared_ptr<AndroidAudioPlayer>> livePlayers;
  {
    std::scoped_lock lock(playersMutex_);
    pruneExpiredPlayersLocked();
    for (const auto &player : players_) {
      if (auto livePlayer = player.lock()) {
        livePlayers.push_back(std::move(livePlayer));
      }
    }
  }

  for (const auto &player : livePlayers) {
    player->followPinnedOutputDevice();
  }
}

void NativeOutputRouting::pruneExpiredPlayersLocked() {
  std::erase_if(players_, [](const auto &player) { return player.expired(); });
}

} // namespace audioapi
