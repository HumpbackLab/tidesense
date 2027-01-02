// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pipeline.hpp"

// One immutable stereo pair per blocking mailbox transaction. Run on the
// joint depth worker so the A53 main thread can advance SchurVINS.
class C906Depth {
 public:
  explicit C906Depth(const std::string& calibration);
  ~C906Depth();
  const StereoDepth& geometry() const { return geometry_; }
  const DepthIntrinsics& intrinsics() const { return geometry_.intrinsics(); }
  cv::Mat compute(const cv::Mat& left,const cv::Mat& right,PipelineTiming& timing,NearPair* near_pair=nullptr);
 private:
  struct Session;
  StereoDepth geometry_;
  std::unique_ptr<Session> session_;
};
