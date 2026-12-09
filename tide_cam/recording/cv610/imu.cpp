#include "../recording_backend.hpp"
#include "live-imu.h"

#include <stdexcept>

struct TideRecordingImu::Impl {
    tidesense_openvins::LiveImu imu;
};

TideRecordingProfile tideRecordingProfile()
{
    auto profile = defaultSynchronizedProfile(16, 208);
    for (unsigned i = 0; i < profile.caps.mode_count; ++i) {
        const auto& mode = profile.caps.modes[i];
        if (mode.width == 640 && mode.height == 400 && mode.pixel_format == TIDE_CAM_MONO8) {
            profile.camera.mode = mode;
            break;
        }
    }
    profile.camera.queue = TIDE_CAM_FIFO_DROP_OLDEST;
    profile.camera_gap_limit_ns = 250000000;
    return profile;
}

TideRecordingImu::TideRecordingImu(const std::string& device)
{
    if (device != "auto")
        throw std::runtime_error("Synchronized IMU discovery requires --imu auto");
    impl_.reset(new Impl);
}
TideRecordingImu::~TideRecordingImu() = default;
std::vector<ImuSample> TideRecordingImu::through(uint64_t ns, const volatile sig_atomic_t& interrupted)
{
    std::vector<ImuSample> samples;
    if (impl_ && !interrupted) {
        impl_->imu.through(ns * 1e-9, [&samples](uint64_t timestamp, const auto& gyro, const auto& accel) {
            samples.push_back({timestamp, gyro, accel});
        });
    }
    return samples;
}
void TideRecordingImu::check() const {}
void TideRecordingImu::stop() { impl_.reset(); }
void TideRecordingImu::report() const {}
YAML::Node TideRecordingImu::recordingMetadata() const
{
    YAML::Node metadata;
    metadata["sensor"] = "lsm6dso";
    metadata["frame"] = "imu_chip_xyz";
    metadata["imu_value_domain"] = "raw_si";
    return metadata;
}
