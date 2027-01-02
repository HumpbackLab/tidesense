// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "depth.hpp"
#include "near_depth.hpp"
#include <array>
#include <memory>
struct VisualPose {
  bool valid=false;
  std::array<double,3> p{};
  std::array<double,4> q{{0,0,0,1}}; // x,y,z,w; T_W_B, body/IMU origin in odom.
};
// One native DDS node and one pending snapshot. Joint mode also publishes
// tracking and valid poses using the depth acquisition timestamp.
class DepthRos {
 public:
  explicit DepthRos(const DepthIntrinsics& info);
  DepthRos(const StereoDepth& stereo,bool near_pass);
  ~DepthRos();
  // Asynchronous AI depth: publish all VIO updates, then submit only the
  // completed depth with its acquisition timestamp.
  bool submitPose(uint64_t stamp,const VisualPose& pose);
  bool submit(uint64_t stamp,const cv::Mat& depth,const VisualPose& pose={},const NearPair& pair={});
 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
