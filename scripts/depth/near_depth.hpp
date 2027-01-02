// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "depth.hpp"

// Owned 2x reductions of the rectified pair, in calibrated matching order.
// The underlying C906/TPU buffers may be reused as soon as reduce() returns.
using NearPair = std::array<cv::Mat,2>;

class NearDepth {
 public:
  explicit NearDepth(const StereoDepth& geometry);
  static NearPair reduce(const cv::Mat& reference,const cv::Mat& target);
  void merge(const NearPair& pair,cv::Mat depth);
 private:
  double scale_;
  cv::Mat valid_[2],forward_,reverse_,flipped_[2];
  cv::Ptr<cv::StereoBM> matcher_;
};
