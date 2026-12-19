// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mavlink_output.hpp"
#include "ros_bridge.hpp"

// One producer per run: either the visual frontend or the IMU prediction worker.
class PoseOutput {
 public:
  PoseOutput(RosBridge& ros, MavlinkOutput* mavlink, int64_t ros_offset_ns, unsigned hz = 0)
      : ros_(ros), mavlink_(mavlink), offset_(ros_offset_ns),
        period_(hz ? 1000000000ULL / hz : 0) {}

  void submit(uint64_t stamp_ns, bool valid, const double* p = nullptr,
              const double* q = nullptr, const double* velocity = nullptr) {
    if (!valid) {
      next_ = 0;  // Forward tracking loss and the first recovered pose immediately.
    } else if (period_) {
      if (stamp_ns < next_) return;
      // Advance from the deadline to avoid accumulating IMU sample jitter.
      next_ = (stamp_ns - next_ >= period_ ? stamp_ns : next_) + period_;
    }
    ros_.submit(uint64_t(int64_t(stamp_ns) + offset_), valid, p, q);
    if (mavlink_) mavlink_->submit(stamp_ns, valid, p, q, velocity);
  }

 private:
  RosBridge& ros_;
  MavlinkOutput* mavlink_;
  const int64_t offset_;
  const uint64_t period_;
  uint64_t next_ = 0;
};
