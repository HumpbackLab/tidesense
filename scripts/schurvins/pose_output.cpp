// SPDX-License-Identifier: GPL-3.0-or-later
#include "pose_output.hpp"
#include <yaml-cpp/yaml.h>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <unistd.h>

using Eigen::Quaterniond;
using Eigen::Vector3d;

PoseConfig PoseConfig::load() {
  PoseConfig config;
  // Reuse the existing board configuration file, even for ROS-only mounts.
  const char* path = std::getenv("SCHUR_MAVLINK_CONFIG");
  if (!path) {
    path = "/mnt/data/tide-configurator/mavlink.yaml";
    if (access(path, F_OK) != 0 && errno == ENOENT) return config;
  }
  const auto yaml = YAML::LoadFile(path);
  config.serial = yaml["enabled"].as<bool>();
  const auto angles = yaml["mount_rpy_deg"];
  // A board with no saved vehicle configuration starts with just "enabled: false".
  if (!config.serial && !yaml["output_frame"] && !angles) return config;
  const std::string frame = yaml["output_frame"] ? yaml["output_frame"].as<std::string>()
                                                 : (config.serial ? "frd" : "flu");
  if (frame == "frd") config.frame = Frame::Frd;
  else if (frame == "flu") config.frame = Frame::Flu;
  else throw std::runtime_error("output_frame must be frd or flu");

  if (!angles.IsSequence() || angles.size() != 3)
    throw std::runtime_error("Expected mount_rpy_deg: [roll, pitch, yaw]");
  Vector3d rpy;
  for (int i=0; i<3; ++i) rpy[i] = angles[i].as<double>();
  if (!rpy.allFinite() || rpy.cwiseAbs().maxCoeff() > 180)
    throw std::runtime_error("Mount angles must be within +/-180 degrees");
  rpy *= std::acos(-1.0) / 180;
  config.mounted = true;
  config.vehicle_cam_frd = Eigen::AngleAxisd(rpy.z(), Vector3d::UnitZ()) *
                           Eigen::AngleAxisd(rpy.y(), Vector3d::UnitY()) *
                           Eigen::AngleAxisd(rpy.x(), Vector3d::UnitX());
  if (config.serial) {
    if (yaml["device"]) config.device = yaml["device"].as<std::string>();
    if (yaml["baud"]) config.baud = yaml["baud"].as<int>();
    if (yaml["system_id"]) config.system_id = yaml["system_id"].as<int>();
  }
  return config;
}

PoseOutput::PoseOutput(RosBridge& ros, const PoseConfig& config, const Quaterniond& imu_cam,
                       int64_t ros_offset_ns, unsigned hz)
    : ros_(ros), mavlink_(config), frame_(config.frame), mounted_(config.mounted), offset_(ros_offset_ns),
      period_(hz ? 1000000000ULL / hz : 0) {
  if (!mounted_) return;
  // The calibrated optical axes are right, down, forward. Mount angles always use FRD.
  Eigen::Matrix3d optical_frd;
  optical_frd << 0,1,0, 0,0,1, 1,0,0;
  imu_body_ = (imu_cam * Quaterniond(optical_frd) * config.vehicle_cam_frd.conjugate()).normalized();
  if (frame_ == PoseConfig::Frame::Flu) imu_body_ *= Quaterniond(0, 1, 0, 0);
}

void PoseOutput::submit(uint64_t stamp, bool valid, const double* p, const double* q,
                        const double* velocity) {
  const uint64_t ros_stamp = uint64_t(int64_t(stamp) + offset_);
  if (!valid || !p || !q || !Eigen::Map<const Vector3d>(p).allFinite() ||
      !Eigen::Map<const Quaterniond>(q).coeffs().allFinite() ||
      Eigen::Map<const Quaterniond>(q).norm() < 0.5) {
    next_ = 0;
    ros_.submit(ros_stamp, false);
    mavlink_.submit(stamp, false, nullptr, nullptr, nullptr);
    return;
  }
  if (period_ && stamp < next_) return;
  if (!mounted_) {
    ros_.submit(ros_stamp, true, p, q);
  } else {
    const Quaterniond world_body = Eigen::Map<const Quaterniond>(q).normalized() * imu_body_;
    if (!aligned_) {
      // Fix heading once, before transport queues or UART congestion can drop a pose.
      Vector3d forward = world_body * Vector3d::UnitX();
      forward.z() = 0;
      if (forward.norm() < 1e-3) return;
      Eigen::Matrix3d axes;
      axes.col(0) = forward.normalized();
      axes.col(2) = Vector3d(0, 0, frame_ == PoseConfig::Frame::Frd ? -1 : 1);
      axes.col(1) = axes.col(2).cross(axes.col(0));
      local_world_ = Quaterniond(axes.transpose());
      aligned_ = true;
    }
    const Vector3d position = local_world_ * Eigen::Map<const Vector3d>(p);
    const Quaterniond orientation = (local_world_ * world_body).normalized();
    ros_.submit(ros_stamp, true, position.data(), orientation.coeffs().data());
    if (mavlink_.enabled()) {
      Vector3d v = Vector3d::Constant(NAN);
      if (velocity && Eigen::Map<const Vector3d>(velocity).allFinite()) {
        // BODY_FLU is reserved in MAVLink. Express FLU velocity in the fixed local frame.
        const auto rotation = frame_ == PoseConfig::Frame::Frd ? world_body.conjugate() : local_world_;
        v = rotation * Eigen::Map<const Vector3d>(velocity);
      }
      mavlink_.submit(stamp, true, position.data(), orientation.coeffs().data(), v.data());
    }
  }
  // Advance from the deadline to avoid accumulating IMU sample jitter.
  if (period_) next_ = stamp - next_ >= period_ ? stamp + period_ : next_ + period_;
}
