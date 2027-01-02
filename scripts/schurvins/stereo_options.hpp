// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <svo/frame_handler_stereo.h>
#include <svo/initialization.h>
#include <svo/reprojector.h>
#include <svo/direct/depth_filter.h>
#include <svo/direct/feature_detection.h>

// Standalone and joint depth modes use the same estimator and pose policy.
struct StereoVioOptions {
  svo::BaseOptions base;
  svo::DetectorOptions detector;
  svo::ReprojectorOptions reproj;
  svo::DepthFilterOptions depth;
  svo::InitializationOptions init;
  bool health_gate = false;

  explicit StereoVioOptions(bool use_imu) {
    base.use_imu = use_imu;
    base.max_n_kfs = 5;
    base.window_size_ = 4;
    base.quality_min_fts = 20;
    base.img_align_max_level = 3;
    base.img_align_min_level = 1;
    base.trace_statistics = false;
    detector.cell_size = 25;
    detector.detector_type = svo::DetectorType::kFast;
    detector.threshold_primary = 10;
    detector.min_level = 0;
    reproj.cell_size = detector.cell_size;
    reproj.max_n_features_per_frame = 120;
    depth.use_threaded_depthfilter = false;
    depth.max_n_seeds_per_frame = 240;
    init.init_type = svo::InitializerType::kStereo;
    init.init_min_features = 20;

    if (const char* value = std::getenv("SCHUR_HEALTH_GATE")) {
      if (std::string(value) != "0" && std::string(value) != "1")
        throw std::runtime_error("SCHUR_HEALTH_GATE must be 0 or 1");
      health_gate = *value == '1';
    }
  }

  bool tracking(const svo::FrameHandlerStereo& vio) const {
    // A low-quality frame may force a keyframe without leaving Tracking.
    return vio.stage() == svo::Stage::kTracking &&
        (!health_gate || vio.trackingQuality() != svo::TrackingQuality::kInsufficient);
  }
};
