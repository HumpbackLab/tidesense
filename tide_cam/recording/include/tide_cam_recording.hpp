#pragma once

#include "tide_cam.h"
#include "tide_imu_sample.hpp"

#include <csignal>
#include <memory>
#include <string>
#include <vector>
#include <yaml-cpp/yaml.h>

// Defaults for synchronized calibration. Modes are backed by tide_cam's static
// capability storage. The recorder may select a supported mode explicitly.
struct TideRecordingProfile {
    tide_cam_config camera{};
    tide_cam_caps caps{};
    unsigned writer_capacity;
    unsigned imu_hz;
    unsigned camera_gap_limit_ns;
};

TideRecordingProfile tideRecordingProfile();
int tideCamOpenForPreview(const tide_cam_config*, tide_cam**, char*, uint32_t);

class TideRecordingImu {
public:
    explicit TideRecordingImu(const std::string& device);
    ~TideRecordingImu();
    std::vector<ImuSample> through(uint64_t image_ns, const volatile sig_atomic_t& interrupted);
    void check() const;
    void stop();
    void report() const;
    YAML::Node recordingMetadata() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct TidePreviewFrame {
    unsigned width, height;
    uint64_t sequence, timestamp_ns;
    struct Plane {
        const uint8_t* data;
        size_t stride;
    };
    Plane planes[2]; // Null data represents a missing view in partial preview.
};

class TidePreviewEncoder {
public:
    TidePreviewEncoder(unsigned width, unsigned height);
    ~TidePreviewEncoder();
    static tide_cam_mode outputMode(unsigned width, unsigned height, unsigned camera_count);
    std::vector<uint8_t> encode(const TidePreviewFrame&);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
