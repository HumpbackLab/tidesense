// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "depth.hpp"
#include <memory>

#include "timing.hpp"

// US3Net uses two rectified views. The model's "left" input means the
// positive-disparity reference, which can be the physical right camera.
class US3Net {
 public:
  US3Net(const std::string& calibration,const std::string& model);
  ~US3Net();
  const StereoDepth& geometry() const { return geometry_; }
  cv::Mat compute(const cv::Mat& left,const cv::Mat& right,PipelineTiming& timing);
 private:
  cv::Mat infer(const cv::Mat& reference,const cv::Mat& target,PipelineTiming& timing);
  struct Network;
  StereoDepth geometry_;
  std::unique_ptr<Network> net_;
  cv::Mat reduced_[2];
};
