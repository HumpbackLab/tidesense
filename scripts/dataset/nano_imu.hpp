#pragma once

#include "live-imu.h"

class NanoDatasetImu {
 public:
  explicit NanoDatasetImu(const std::string&) {}

  std::vector<ImuSample> through(uint64_t image_ns, const volatile sig_atomic_t& interrupted) {
   std::vector<ImuSample> samples;
   if (!interrupted) {
    imu_.through(image_ns * 1e-9, [&samples](uint64_t timestamp, const auto& gyro, const auto& accel) {
     samples.push_back({timestamp, gyro, accel});
    });
   }
   return samples;
  }

  void check() const {}
  void stop() {}
  YAML::Node recordingMetadata() const {
   YAML::Node metadata;
   metadata["sensor"]="lsm6dso";
   metadata["frame"]="imu_chip_xyz";
   metadata["imu_value_domain"]="raw_si";
   return metadata;
  }

 private:
  tidesense_openvins::LiveImu imu_;
};
