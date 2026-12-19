// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Eigen/Geometry>
#include <cstdint>
#include <memory>

class MavlinkOutput {
 public:
  // Construct only for live --vio. A missing default config disables output.
  explicit MavlinkOutput(const Eigen::Quaterniond& q_imu_cam0);
  ~MavlinkOutput();
  bool enabled() const { return bool(impl_); }
  // Same world/body pose as ROS, quaternion xyzw. Velocity is optional.
  void submit(uint64_t stamp_ns, bool tracking, const double* p, const double* q,
              const double* velocity);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
