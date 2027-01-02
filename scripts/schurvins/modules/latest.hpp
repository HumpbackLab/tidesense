// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <utility>

namespace tide {

// Single-producer/single-consumer mailbox. Never hold the lock while
// processing an item or waiting for an input frame.
template<class T>
class Latest {
 public:
  void configure(unsigned hz) {
    std::lock_guard<std::mutex> lock(mutex_);
    next_ = 0;
    period_ = hz ? 1000000000ULL / hz : 0;
    pending_ = false;
    value_ = T{};
    if (hz) busy = overwritten = 0;
    active_.store(hz != 0);
  }
  // Returns true if a sleeping consumer needs to be woken up.
  bool submit(uint64_t stamp, const T& value) {
    if (!active_.load()) return false;
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock) { ++busy; return false; }
    if (!period_ || stamp < next_) return false;
    // Advance the deadline, not the last selected acquisition. At 20 Hz
    // this schedules 3 out of every 4 frames for a 15 Hz consumer.
    next_ = (stamp - next_ >= period_ ? stamp : next_) + period_;
    const bool notify = !pending_;
    if (pending_) ++overwritten;
    value_ = value;
    pending_ = true;
    return notify;
  }
  bool take(T& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!pending_) return false;
    pending_ = false;
    value = std::move(value_);
    return true;
  }
  std::atomic<uint64_t> busy{0}, overwritten{0};
 private:
  std::mutex mutex_;
  std::atomic<bool> active_{false};
  bool pending_ = false;
  uint64_t next_ = 0, period_ = 0;
  T value_{};
};
} // namespace tide
