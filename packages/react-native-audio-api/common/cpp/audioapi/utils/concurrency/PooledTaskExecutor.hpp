#pragma once

#include <audioapi/utils/Macros.h>
#include <audioapi/utils/concurrency/ITaskExecutor.h>
#include <audioapi/utils/concurrency/ThreadPool.hpp>

#include <cstddef>
#include <functional>
#include <utility>

namespace audioapi {

/// @brief Several workers behind a round-robin load balancer. Tasks may run concurrently and
/// out of scheduling order, which suits independent jobs such as decoding separate files.
class PooledTaskExecutor : public ITaskExecutor {
 public:
  static constexpr size_t DEFAULT_WORKER_COUNT = 4;
  static constexpr size_t DEFAULT_LOAD_BALANCER_QUEUE_SIZE = 32;
  static constexpr size_t DEFAULT_WORKER_QUEUE_SIZE = 32;

  explicit PooledTaskExecutor(
      size_t workerCount = DEFAULT_WORKER_COUNT,
      size_t loadBalancerQueueSize = DEFAULT_LOAD_BALANCER_QUEUE_SIZE,
      size_t workerQueueSize = DEFAULT_WORKER_QUEUE_SIZE)
      : pool_(workerCount, loadBalancerQueueSize, workerQueueSize) {}
  DELETE_COPY_AND_MOVE(PooledTaskExecutor);
  ~PooledTaskExecutor() override = default;

  void schedule(std::function<void()> &&task) override {
    pool_.schedule(std::move(task));
  }

 private:
  PromiseVendorThreadPool pool_;
};

} // namespace audioapi
