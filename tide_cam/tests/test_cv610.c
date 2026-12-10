#include "backend.h"
#include "camera.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct camera {
    unsigned read_count;
    int stopped;
};

static struct camera_options opened_options;
static int fail_open;
static int close_count;

struct camera *camera_open_with_options(const struct camera_options *options)
{
    opened_options = *options;
    return fail_open ? NULL : calloc(1, sizeof(struct camera));
}

int camera_read_frame(struct camera *camera, uint8_t *pixels,
                      struct camera_frame *info)
{
    static const struct camera_frame frames[] = {
        {100000000, UINT32_MAX - 1}, {116666000, 0}, {150000000, 4}, {166666000, 5},
    };
    unsigned n = camera->read_count++;
    if (n == 0)
        return CAMERA_FRAME_TIMEOUT;
    if (n > sizeof(frames) / sizeof(frames[0]))
        return CAMERA_FRAME_ERROR;
    *info = frames[n - 1];
    pixels[0] = 123;
    return CAMERA_FRAME_OK;
}

int camera_stop(struct camera *camera)
{
    camera->stopped = 1;
    return 0;
}

void camera_close(struct camera *camera)
{
    assert(camera->stopped);
    ++close_count;
    free(camera);
}

int main(void)
{
    tide_cam_caps caps;
    assert(tide_cam_query_caps(&caps) == TIDE_CAM_OK);
    assert(caps.camera_count == 1 && caps.mode_count == 2);
    assert(caps.modes[1].width == 640 && caps.modes[1].height == 400);
    assert(caps.sync_modes == 1u << TIDE_CAM_SYNC_NONE);
    assert(caps.free_run_fps_default.num == 60 && caps.free_run_fps_default.den == 1);
    tide_cam_config config;
    assert(tide_cam_config_init(&config, sizeof(config)) == TIDE_CAM_OK);
    assert(config.mode.width == 1280 && config.mode.height == 800 && config.sync == TIDE_CAM_SYNC_NONE);

    tide_cam *handle;
    char error[TIDE_CAM_ERROR_SIZE];
    config.fps.num = 30;
    assert(tide_cam_open(&config, &handle, error, sizeof(error)) == TIDE_CAM_UNSUPPORTED && !handle);
    config.fps = caps.free_run_fps_default;
    config.jpeg_quality = 90;
    assert(tide_cam_open(&config, &handle, error, sizeof(error)) == TIDE_CAM_UNSUPPORTED && !handle);
    config.jpeg_quality = 0;
    config.right_inverted = 1;
    assert(tide_cam_open(&config, &handle, error, sizeof(error)) == TIDE_CAM_UNSUPPORTED && !handle);
    config.right_inverted = 0;
    config.queue = TIDE_CAM_FIFO;
    config.left_inverted = 1;
    config.exposure_max_us = 1000;

    tide_cam_backend *backend, *other;
    fail_open = 1;
    assert(tide_backend_open(&config, &backend, error) == TIDE_CAM_IO && !backend);
    fail_open = 0;
    assert(tide_backend_open(&config, &backend, error) == TIDE_CAM_OK);
    assert(tide_backend_open(&config, &other, error) == TIDE_CAM_BUSY && !other);
    assert(opened_options.exposure_max_us == 1000 && opened_options.inverted == 1);

    uint8_t *pixels = malloc(CAMERA_WIDTH * CAMERA_HEIGHT);
    assert(pixels);
    tide_cam_frame_set frame;
    assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_TIMEOUT);
    assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_OK);
    assert(frame.sequence == 1 && frame.camera_count == 1 && frame.timestamp_ns == 100000000);
    assert(frame.timestamp_kind == TIDE_CAM_TIMESTAMP_VI_ARRIVAL);
    assert(frame.frames[0].camera_id == 0 && frame.frames[0].pixel_format == TIDE_CAM_MONO8);
    assert(frame.frames[0].stride == CAMERA_WIDTH && frame.frames[0].height == CAMERA_HEIGHT);
    assert(frame.frames[0].data_size == CAMERA_WIDTH * CAMERA_HEIGHT);
    assert(frame.frames[0].sensor_sequence == 1 && frame.frames[0].data[0] == 123);
    assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_OK);
    assert(frame.sequence == 2 && frame.frames[0].sensor_sequence == 2);
    assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_DISCONTINUITY);
    assert(tide_backend_close(backend, error) == TIDE_CAM_OK);

    config.queue = TIDE_CAM_LATEST;
    assert(tide_backend_open(&config, &backend, error) == TIDE_CAM_OK);
    assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_TIMEOUT);
    for (unsigned i = 0; i < 3; ++i)
        assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_OK);
    assert(frame.sequence == 3 && frame.frames[0].sensor_sequence == 4);
    assert(tide_backend_read(backend, &frame, pixels, error) == TIDE_CAM_DISCONTINUITY);
    assert(tide_backend_close(backend, error) == TIDE_CAM_OK && close_count == 2);
    free(pixels);
}
