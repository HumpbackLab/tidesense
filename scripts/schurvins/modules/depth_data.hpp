// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "module.hpp"
#include "depth.hpp"

namespace tide {
struct DepthData {
  FrameInfo info;      // belongs to the source pair, even if newer frames have arrived
  DepthIntrinsics camera;
  cv::Mat mm;          // 16UC1 depth along the optical axis, zero is invalid
};
} // namespace tide
