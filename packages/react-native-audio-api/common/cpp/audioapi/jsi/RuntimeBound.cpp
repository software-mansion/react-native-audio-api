#include <audioapi/jsi/RuntimeBound.h>

#include <memory>
#include <mutex>
#include <utility>

namespace audioapi::detail {

namespace {

/// Runtime data that releases the store when the runtime releases its data, which both Hermes and
/// JSI's default implementation do while the runtime still exists.
class StoreReleaser {
 public:
  explicit StoreReleaser(std::shared_ptr<RuntimeBoundStore> store) : store_(std::move(store)) {}
  ~StoreReleaser() {
    store_->releaseAll();
  }
  DELETE_COPY_AND_MOVE(StoreReleaser);

  [[nodiscard]] const std::shared_ptr<RuntimeBoundStore> &store() const noexcept {
    return store_;
  }

 private:
  std::shared_ptr<RuntimeBoundStore> store_;
};

// Generated with `uuidgen`; never change it or reuse it for other runtime data.
constexpr facebook::jsi::UUID kStoreUuid{0x0f35ac2b, 0x2da5, 0x4669, 0x8ba2, 0xf0e19fd19134};

} // namespace

std::shared_ptr<RuntimeBoundStore> RuntimeBoundStore::of(facebook::jsi::Runtime &runtime) {
  if (auto data = runtime.getRuntimeData(kStoreUuid)) {
    return std::static_pointer_cast<StoreReleaser>(data)->store();
  }
  auto releaser = std::make_shared<StoreReleaser>(std::make_shared<RuntimeBoundStore>());
  runtime.setRuntimeData(kStoreUuid, releaser);
  return releaser->store();
}

void RuntimeBoundStore::releaseAll() noexcept {
  std::scoped_lock lock(mutex_);
  released_ = true;
  for (auto *slot : slots_) {
    slot->destroyValue();
  }
  slots_.clear();
}

bool RuntimeBoundStore::registerSlot(RuntimeBoundSlotBase *slot) {
  std::scoped_lock lock(mutex_);
  if (released_) {
    return false;
  }
  slots_.insert(slot);
  return true;
}

void RuntimeBoundStore::unregisterSlot(RuntimeBoundSlotBase *slot) noexcept {
  slots_.erase(slot);
}

} // namespace audioapi::detail
