#include <audioapi/jsi/utils/RuntimeBound.h>

#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace audioapi::detail {

namespace {

namespace jsi = facebook::jsi;

/// Releases the store when the runtime finalizes its heap. Newer Hermes versions do so on a
/// background thread, which the runtime's destructor joins before it frees the storage of JS values,
/// so destroying them here is safe.
class StoreReleaser final : public jsi::NativeState {
 public:
  explicit StoreReleaser(std::shared_ptr<RuntimeBoundStore> store) : store_(std::move(store)) {}
  ~StoreReleaser() override {
    store_->releaseAll();
  }
  DELETE_COPY_AND_MOVE(StoreReleaser);

  [[nodiscard]] const std::shared_ptr<RuntimeBoundStore> &store() const noexcept {
    return store_;
  }

 private:
  std::shared_ptr<RuntimeBoundStore> store_;
};

constexpr auto STORE_PROPERTY = "__audioapiRuntimeBoundStore";

} // namespace

// `jsi::Runtime::setRuntimeData` is made for this, but only exists since React Native 0.81.
std::shared_ptr<RuntimeBoundStore> RuntimeBoundStore::of(jsi::Runtime &runtime) {
  auto global = runtime.global();
  auto existingHolder = global.getProperty(runtime, STORE_PROPERTY);
  if (existingHolder.isObject()) {
    auto holder = existingHolder.getObject(runtime);
    // Anything else under the name (set by JS before the first store) must not be read as ours.
    if (!holder.hasNativeState<StoreReleaser>(runtime)) {
      throw jsi::JSError(
          runtime, std::string("globalThis.") + STORE_PROPERTY + " is taken by another object");
    }
    return holder.getNativeState<StoreReleaser>(runtime)->store();
  }

  auto store = std::make_shared<RuntimeBoundStore>();
  jsi::Object holder(runtime);
  holder.setNativeState(runtime, std::make_shared<StoreReleaser>(store));

  // `defineProperty` makes the property read-only and permanent by default, so the holder is
  // collected only with the runtime.
  jsi::Object descriptor(runtime);
  descriptor.setProperty(runtime, "value", holder);
  global.getPropertyAsObject(runtime, "Object")
      .getPropertyAsFunction(runtime, "defineProperty")
      .call(runtime, global, jsi::String::createFromAscii(runtime, STORE_PROPERTY), descriptor);
  return store;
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
