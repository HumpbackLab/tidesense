#include "recording_backend.hpp"

#include <algorithm>
#include <stdexcept>

// The preview encoder is destroyed before the camera closes. Retain the
// backend media resources even if capture stops ahead of preview.
extern "C" int tide_cam_open_retaining_media(const tide_cam_config*, tide_cam**, char*, uint32_t);

int tideCamOpenForPreview(const tide_cam_config* config, tide_cam** camera, char* error, uint32_t error_size)
{
    return tide_cam_open_retaining_media(config, camera, error, error_size);
}

tide_cam_mode TidePreviewEncoder::outputMode(unsigned width, unsigned height, unsigned camera_count)
{
    if (!width || !height)
        throw std::runtime_error("Invalid preview dimensions");
    const unsigned scaled_width = std::min(width, 640u);
    const unsigned scaled_height = (height*scaled_width/width+1) & ~1u;
    return {camera_count*scaled_width, scaled_height, TIDE_CAM_MONO8};
}

TideRecordingProfile defaultSynchronizedProfile(unsigned capacity, unsigned imu_hz)
{
    TideRecordingProfile profile{};
    if (tide_cam_query_caps(&profile.caps) ||
        tide_cam_config_init(&profile.camera, sizeof(profile.camera)))
        throw std::runtime_error("Cannot initialize camera settings");
    if (!(profile.caps.sync_modes & (1u << TIDE_CAM_SYNC_HARDWARE)) || !profile.caps.hardware_sync_fps.den)
        throw std::runtime_error("Hardware-synchronized capture is unavailable");
    profile.camera.sync = TIDE_CAM_SYNC_HARDWARE;
    profile.camera.fps = {};
    profile.camera.queue = TIDE_CAM_FIFO;
    profile.camera.buffer_count = 8;
    profile.writer_capacity = capacity;
    profile.imu_hz = imu_hz;
    profile.camera_gap_limit_ns = 75000000;
    return profile;
}
