// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>

struct PoseConfig;

class MavlinkOutput {
 public:
  explicit MavlinkOutput(const PoseConfig& config);
  ~MavlinkOutput();
  bool enabled() const { return bool(impl_); }
  // Same world/body pose as ROS, quaternion xyzw. Unknown velocity is NaN.
  void submit(uint64_t stamp_ns, bool tracking, const double* p, const double* q,
              const double* velocity);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
