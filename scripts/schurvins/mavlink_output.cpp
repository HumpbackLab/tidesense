// SPDX-License-Identifier: GPL-3.0-or-later
#include "pose_output.hpp"
#include <common/mavlink.h>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {

speed_t serialSpeed(int baud) {
  switch (baud) {
    case 115200: return B115200;
    case 230400: return B230400;
    case 460800: return B460800;
    case 921600: return B921600;
    default: throw std::runtime_error("MAVLink baud must be 115200, 230400, 460800 or 921600");
  }
}

}

struct MavlinkOutput::Impl {
  int fd = -1;
  uint8_t system_id = 1, resets = 0;
  const bool flu;
  bool tracking = false;
  uint64_t sent = 0, dropped = 0;
  mavlink_status_t status{};
  uint8_t packet[MAVLINK_MAX_PACKET_LEN];
  size_t offset = 0, length = 0;

  explicit Impl(const PoseConfig& config) : flu(config.frame == PoseConfig::Frame::Flu) {
    const auto& device = config.device;
    const int baud = config.baud;
    const auto speed = serialSpeed(baud);
    if (config.system_id < 1 || config.system_id > 255) throw std::runtime_error("MAVLink system_id must be 1..255");
    system_id = config.system_id;

    fd = open(device.c_str(), O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    termios tty{};
    if (fd >= 0 && tcgetattr(fd, &tty) == 0) {
      cfmakeraw(&tty);
      tty.c_cflag &= ~(CSTOPB | CRTSCTS);
      tty.c_cflag |= CLOCAL | CREAD;
      if (!cfsetispeed(&tty, speed) && !cfsetospeed(&tty, speed) && !tcsetattr(fd, TCSANOW, &tty)) {
        std::cerr << "MAVLink 2 ODOMETRY: " << device << " " << baud << " 8N1, sysid=" << config.system_id << '\n';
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
    if (!valid) {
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

    mavlink_odometry_t odom{};
    odom.time_usec = stamp_ns / 1000;
    odom.frame_id = flu ? MAV_FRAME_LOCAL_FLU : MAV_FRAME_LOCAL_FRD;
    odom.child_frame_id = flu ? MAV_FRAME_LOCAL_FLU : MAV_FRAME_BODY_FRD;
    odom.estimator_type = MAV_ESTIMATOR_TYPE_VIO;
    odom.reset_counter = resets;
    odom.x = position[0]; odom.y = position[1]; odom.z = position[2];
    odom.q[0] = orientation[3]; odom.q[1] = orientation[0]; odom.q[2] = orientation[1]; odom.q[3] = orientation[2];
    odom.vx = velocity[0]; odom.vy = velocity[1]; odom.vz = velocity[2];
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

MavlinkOutput::MavlinkOutput(const PoseConfig& config) {
  if (config.serial) impl_.reset(new Impl(config));
}
MavlinkOutput::~MavlinkOutput() = default;

void MavlinkOutput::submit(uint64_t stamp_ns, bool tracking, const double* p, const double* q,
                           const double* velocity) {
  if (impl_) impl_->submit(stamp_ns, tracking, p, q, velocity);
}
