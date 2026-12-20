// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mavlink_output.hpp"
#include "ros_bridge.hpp"
#include <Eigen/Geometry>
#include <string>

struct PoseConfig {
  enum class Frame { Frd, Flu };
  Frame frame = Frame::Flu;
  bool mounted = false;
  Eigen::Quaterniond vehicle_cam_frd = Eigen::Quaterniond::Identity();
  bool serial = false;
  std::string device = "/dev/ttyS1";
  int baud = 115200, system_id = 1;

  static PoseConfig load();
  const char* frameId() const {
    if (!mounted) return "odom";
    return frame == Frame::Frd ? "odom_frd" : "odom_flu";
  }
};

// One producer per run: either the visual frontend or the IMU prediction worker.
class PoseOutput {
 public:
  PoseOutput(RosBridge& ros, const PoseConfig& config, const Eigen::Quaterniond& imu_cam,
             int64_t ros_offset_ns, unsigned hz = 0);
  void submit(uint64_t stamp_ns, bool valid, const double* p = nullptr,
              const double* q = nullptr, const double* velocity = nullptr);

 private:
  RosBridge& ros_;
  MavlinkOutput mavlink_;
  const PoseConfig::Frame frame_;
  const bool mounted_;
  const int64_t offset_;
  const uint64_t period_;
  uint64_t next_ = 0;
  bool aligned_ = false;
  Eigen::Quaterniond imu_body_, local_world_;
};
