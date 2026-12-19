// SPDX-License-Identifier: GPL-3.0-or-later
#include "mavlink_output.hpp"
#include <common/mavlink.h>
#include <yaml-cpp/yaml.h>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {
using Eigen::Quaterniond;
using Eigen::Vector3d;

speed_t serialSpeed(int baud) {
  switch (baud) {
    case 115200: return B115200;
    case 230400: return B230400;
    case 460800: return B460800;
    case 921600: return B921600;
    default: throw std::runtime_error("MAVLink baud must be 115200, 230400, 460800 or 921600");
  }
}

Quaterniond mounting(const YAML::Node& angles) {
  if (!angles.IsSequence() || angles.size() != 3)
    throw std::runtime_error("MAVLink requires mount_rpy_deg: [roll, pitch, yaw]");
  Vector3d rpy;
  for (int i=0; i<3; ++i) rpy[i] = angles[i].as<double>();
  if (!rpy.allFinite() || rpy.cwiseAbs().maxCoeff() > 180)
    throw std::runtime_error("MAVLink mount angles must be within +/-180 degrees");
  rpy *= std::acos(-1.0) / 180;
  return Eigen::AngleAxisd(rpy.z(), Vector3d::UnitZ()) *
         Eigen::AngleAxisd(rpy.y(), Vector3d::UnitY()) *
         Eigen::AngleAxisd(rpy.x(), Vector3d::UnitX());
}
}

struct MavlinkOutput::Impl {
  int fd = -1;
  uint8_t system_id = 1, resets = 0;
  Quaterniond imu_vehicle, local_world;
  bool aligned = false, tracking = false;
  uint64_t sent = 0, dropped = 0;
  mavlink_status_t status{};
  uint8_t packet[MAVLINK_MAX_PACKET_LEN];
  size_t offset = 0, length = 0;

  Impl(const YAML::Node& config, const Quaterniond& imu_cam) {
    const auto device = config["device"] ? config["device"].as<std::string>() : "/dev/ttyS1";
    const int baud = config["baud"] ? config["baud"].as<int>() : 115200;
    const auto speed = serialSpeed(baud);
    const int id = config["system_id"] ? config["system_id"].as<int>() : 1;
    if (id < 1 || id > 255) throw std::runtime_error("MAVLink system_id must be 1..255");
    system_id = id;
    // Optical coordinates of the camera's forward, right and down axes: Z, X, Y.
    Eigen::Matrix3d optical_frd;
    optical_frd << 0,1,0, 0,0,1, 1,0,0;
    const auto vehicle_frd = mounting(config["mount_rpy_deg"]);
    imu_vehicle = (imu_cam * Quaterniond(optical_frd) * vehicle_frd.conjugate()).normalized();

    fd = open(device.c_str(), O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    termios tty{};
    if (fd >= 0 && tcgetattr(fd, &tty) == 0) {
      cfmakeraw(&tty);
      tty.c_cflag &= ~(CSTOPB | CRTSCTS);
      tty.c_cflag |= CLOCAL | CREAD;
      if (!cfsetispeed(&tty, speed) && !cfsetospeed(&tty, speed) && !tcsetattr(fd, TCSANOW, &tty)) {
        std::cerr << "MAVLink 2 ODOMETRY: " << device << " " << baud << " 8N1, sysid=" << id << '\n';
        return;
      }
    }
    const std::string error = std::strerror(errno);
    if (fd >= 0) close(fd);
    throw std::runtime_error("MAVLink UART " + device + ": " + error);
  }

  ~Impl() {
    if (fd >= 0) close(fd);
    std::cerr << "MAVLink: sent=" << sent << " dropped=" << dropped << '\n';
  }

  // Keep at most one partial packet. Never stall pose output on a slow UART.
  bool flush() {
    if (offset == length) return true;
    const auto n = write(fd, packet + offset, length - offset);
    if (n < 0) {
      if (errno != EAGAIN && errno != EINTR) {
        std::cerr << "MAVLink UART disabled: " << std::strerror(errno) << '\n';
        close(fd);
        fd = -1;
      }
      return false;
    }
    offset += n;
    if (offset != length) return false;
    ++sent;
    return true;
  }

  void submit(uint64_t stamp_ns, bool valid, const double* position, const double* orientation,
              const double* velocity) {
    if (fd < 0) return;
    if (!valid || !position || !orientation || !Eigen::Map<const Vector3d>(position).allFinite() ||
        !Eigen::Map<const Quaterniond>(orientation).coeffs().allFinite() ||
        Eigen::Map<const Quaterniond>(orientation).norm() < 0.5) {
      if (tracking) ++resets;
      tracking = false;
      offset = length = 0;
      return;
    }
    int queued = 0;
    if (!flush() || (ioctl(fd, TIOCOUTQ, &queued) == 0 && queued > 0)) {
      ++dropped;
      return;
    }

    const Quaterniond world_vehicle = Eigen::Map<const Quaterniond>(orientation).normalized() * imu_vehicle;
    if (!aligned) {
      // Keep a fixed local heading. SchurVINS world Z is up, PX4 local Z is down.
      Vector3d forward = world_vehicle * Vector3d::UnitX();
      forward.z() = 0;
      if (forward.norm() < 1e-3) return;
      forward.normalize();
      Eigen::Matrix3d axes;
      axes.col(0) = forward;
      axes.col(2) = -Vector3d::UnitZ();
      axes.col(1) = axes.col(2).cross(forward);
      local_world = Quaterniond(axes.transpose());
      aligned = true;
    }
    const Vector3d p = local_world * Eigen::Map<const Vector3d>(position);
    const Quaterniond q = (local_world * world_vehicle).normalized();
    Vector3d v = Vector3d::Constant(NAN);
    if (velocity && Eigen::Map<const Vector3d>(velocity).allFinite())
      v = world_vehicle.conjugate() * Eigen::Map<const Vector3d>(velocity);
    mavlink_odometry_t odom{};
    odom.time_usec = stamp_ns / 1000;
    odom.frame_id = MAV_FRAME_LOCAL_FRD;
    odom.child_frame_id = MAV_FRAME_BODY_FRD;
    odom.estimator_type = MAV_ESTIMATOR_TYPE_VIO;
    odom.reset_counter = resets;
    odom.x = p.x(); odom.y = p.y(); odom.z = p.z();
    odom.q[0] = q.w(); odom.q[1] = q.x(); odom.q[2] = q.y(); odom.q[3] = q.z();
    odom.vx = v.x(); odom.vy = v.y(); odom.vz = v.z();
    odom.rollspeed = odom.pitchspeed = odom.yawspeed = NAN;
    for (int i=0; i<21; ++i) odom.pose_covariance[i] = odom.velocity_covariance[i] = NAN;
    mavlink_message_t message{};
    mavlink_msg_odometry_encode_status(system_id, MAV_COMP_ID_VISUAL_INERTIAL_ODOMETRY,
                                       &status, &message, &odom);
    length = mavlink_msg_to_send_buffer(packet, &message);
    offset = 0;
    tracking = true;
    flush();
  }
};

MavlinkOutput::MavlinkOutput(const Quaterniond& imu_cam) {
  const char* path = std::getenv("SCHUR_MAVLINK_CONFIG");
  if (!path) {
    path = "/mnt/data/tide-configurator/mavlink.yaml";
    if (access(path, F_OK) != 0 && errno == ENOENT) return;
  }
  const auto config = YAML::LoadFile(path);
  if (config["enabled"].as<bool>()) impl_.reset(new Impl(config, imu_cam));
}
MavlinkOutput::~MavlinkOutput() = default;

void MavlinkOutput::submit(uint64_t stamp_ns, bool tracking, const double* p, const double* q,
                           const double* velocity) {
  if (impl_) impl_->submit(stamp_ns, tracking, p, q, velocity);
}
