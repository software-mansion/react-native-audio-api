#pragma once

#include <jsi/jsi.h>

#include <cassert>

#include <audioapi/utils/Macros.h>
#include <concepts>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <utility>

namespace audioapi {

namespace detail {

template <typename T>
concept RuntimeBindable =
    std::derived_from<T, facebook::jsi::Pointer> || std::same_as<T, facebook::jsi::Value>;

class RuntimeBoundSlotBase {
 public:
  RuntimeBoundSlotBase() = default;
  DELETE_COPY_AND_MOVE(RuntimeBoundSlotBase);

 protected:
  ~RuntimeBoundSlotBase() = default;

 private:
  friend class RuntimeBoundStore;
  /// Called by the store, under its mutex.
  virtual void destroyValue() noexcept = 0;
};

/// The values one runtime lends to C++. Every value is destroyed under `mutex_`, either by its last
/// handle (`unregister`) or by the runtime's teardown (`releaseAll`), so the two never overlap.
class RuntimeBoundStore {
 public:
  /// The runtime's store, created the first time it is asked for. JS thread only.
  static std::shared_ptr<RuntimeBoundStore> of(facebook::jsi::Runtime &runtime);

  /// Destroys every value still held and refuses new ones. Called while the runtime is being
  /// destroyed, when its heap is finalized.
  void releaseAll() noexcept;

  /// @return false if the runtime has already released its values. Takes `mutex()` itself.
  [[nodiscard]] bool registerSlot(RuntimeBoundSlotBase *slot);
  /// @note Caller holds `mutex()`, so the slot's value can be destroyed under the same lock.
  void unregisterSlot(RuntimeBoundSlotBase *slot) noexcept;

  [[nodiscard]] std::mutex &mutex() noexcept {
    return mutex_;
  }

 private:
  std::mutex mutex_;
  bool released_ = false;
  std::unordered_set<RuntimeBoundSlotBase *> slots_;
};

template <RuntimeBindable T>
class RuntimeBoundSlot final : public RuntimeBoundSlotBase {
 public:
  RuntimeBoundSlot(std::shared_ptr<RuntimeBoundStore> store, T &&value)
      : store_(std::move(store)), value_(std::make_unique<T>(std::move(value))) {
    if (!store_->registerSlot(this)) {
      assert(false && "RuntimeBound created after its runtime released its data");
      value_.reset();
    }
  }

  ~RuntimeBoundSlot() {
    std::scoped_lock lock(store_->mutex());
    store_->unregisterSlot(this);
    value_.reset();
  }

  DELETE_COPY_AND_MOVE(RuntimeBoundSlot);

  [[nodiscard]] T *get() const noexcept {
    return value_.get();
  }

 private:
  void destroyValue() noexcept override {
    value_.reset();
  }

  // Keeps the mutex alive for the destructor, after the runtime may be gone.
  std::shared_ptr<RuntimeBoundStore> store_;
  std::unique_ptr<T> value_;
};

} // namespace detail

/// @brief A JS value (`jsi::Function`, `jsi::Object`, ...) that C++ keeps past the call that handed
/// it over, without ever outliving its runtime.
///
/// The value belongs to its runtime: it lives in a store that the runtime's global object owns, and
/// that is released while the runtime is being destroyed. Every value still held is destroyed then
/// and every handle to it turns empty. So a handle may be copied, kept in a task that is never run,
/// and destroyed on any thread at any time; destroying it never touches a runtime that is gone,
/// which a plain `jsi::Function` held by C++ would.
///
/// @note `get()` only on the runtime's JS thread, like any use of the value.
template <detail::RuntimeBindable T>
class RuntimeBound {
 public:
  /// @note JS thread only.
  RuntimeBound(facebook::jsi::Runtime &runtime, T &&value)
      : slot_(
            std::make_shared<detail::RuntimeBoundSlot<T>>(
                detail::RuntimeBoundStore::of(runtime),
                std::move(value))) {}

  /// For tests: binds the value to @p store instead of a runtime's.
  RuntimeBound(std::shared_ptr<detail::RuntimeBoundStore> store, T &&value)
      : slot_(std::make_shared<detail::RuntimeBoundSlot<T>>(std::move(store), std::move(value))) {}

  /// @brief The value, or nullptr if there is none or its runtime has released it.
  /// @note JS thread only. Call it in every task: the runtime may be gone by the next one.
  [[nodiscard]] T *get() const noexcept {
    return slot_ == nullptr ? nullptr : slot_->get();
  }

 private:
  std::shared_ptr<detail::RuntimeBoundSlot<T>> slot_;
};

} // namespace audioapi
