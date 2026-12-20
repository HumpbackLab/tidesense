// SPDX-License-Identifier: GPL-3.0-or-later
#include "pose_output.hpp"
#include <cmath>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <string>

// Capture the ROS side of the shared output without a DDS runtime.
struct RosBridge::Impl {};
RosBridge::RosBridge(const char* frame) {
  std::cout << frame << '\n' << std::setprecision(14);
}
RosBridge::~RosBridge() = default;
constexpr int64_t ros_offset = 3000000000LL;
void RosBridge::submit(uint64_t stamp, bool valid, const double* p, const double* q) {
  std::cout << (stamp - ros_offset) / 1000 << ' ' << valid;
  if (valid) {
    for (int i = 0; i < 3; ++i) std::cout << ' ' << p[i];
    for (int i : {3, 0, 1, 2}) std::cout << ' ' << q[i];
  }
  std::cout << '\n';
}

int main(int argc, char** argv) try {
  // IMU is FLU. Simulate two independently calibrated left camera orientations.
  const std::string mode = argc == 2 ? argv[1] : "forward";
  Eigen::Matrix3d imu_cam;
  if (mode == "down")
    imu_cam << 0,-1,0, -1,0,0, 0,0,-1;
  else
    imu_cam << 0,0,1, -1,0,0, 0,-1,0;
  const auto config = PoseConfig::load();
  RosBridge ros(config.frameId());
  const bool visual = mode == "visual";
  const bool full = mode == "full";
  PoseOutput output(ros, config, Eigen::Quaterniond(imu_cam), ros_offset, visual || full ? 0 : 40);
  const Eigen::Vector3d p(1,2,3), v(4,5,6);
  Eigen::Quaterniond q(Eigen::AngleAxisd(std::acos(-1.0)/2, Eigen::Vector3d::UnitZ()));
  const int rate = visual ? 20 : mode == "down" ? 208 : 200;
  const int samples = full ? 30 : rate;
  const auto publish = [&](uint64_t stamp) {
    if (visual) output.submit(stamp, true, p.data(), q.coeffs().data());
    else output.submit(stamp, true, p.data(), q.coeffs().data(), v.data());
  };
  for (int i=0; i<samples; ++i) {
    publish(1000000000ULL + i*1000000000ULL/rate);
  }
  // Both events precede the next 40 Hz deadline.
  const uint64_t last = 1000000000ULL + (samples - 1)*1000000000ULL/rate;
  output.submit(last + 1000000, false);
  q.setIdentity();
  publish(last + 2000000);
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
