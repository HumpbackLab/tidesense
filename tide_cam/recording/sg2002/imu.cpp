#include "../recording_backend.hpp"
#include "live_imu.hpp"

struct TideRecordingImu::Impl : LiveImu {
    explicit Impl(const std::string& device) : LiveImu(device) {}
};

TideRecordingProfile tideRecordingProfile()
{
    auto profile = defaultSynchronizedProfile(64, 200);
    const auto rate = profile.caps.hardware_sync_fps;
    profile.imu_hz = 10 * rate.num / rate.den;
    profile.camera.allow_partial = 1;
    return profile;
}

TideRecordingImu::TideRecordingImu(const std::string& device) : impl_(new Impl(device)) {}
TideRecordingImu::~TideRecordingImu() = default;
std::vector<ImuSample> TideRecordingImu::through(uint64_t ns, const volatile sig_atomic_t& interrupted)
{
    return impl_->through(ns, interrupted);
}
void TideRecordingImu::check() const { impl_->check(); }
void TideRecordingImu::stop() { impl_->stop(); }
void TideRecordingImu::report() const { impl_->report(); }
YAML::Node TideRecordingImu::recordingMetadata() const { return impl_->recordingMetadata(); }
