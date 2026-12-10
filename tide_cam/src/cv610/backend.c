// SPDX-License-Identifier: Apache-2.0
#define _POSIX_C_SOURCE 200809L
#include "backend.h"
#include "camera.h"

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

#ifndef CAMERA_LOCK
#define CAMERA_LOCK "/run/tidesense-nano-camera.lock"
#endif

struct tide_cam_backend {
    struct camera *camera;
    int lock;
    int fsin;
    int fsin_enabled;
    uint64_t sequence;
    uint64_t previous_timestamp_ns;
    uint32_t previous_time_ref, sensor_sequence;
    tide_cam_queue queue;
    tide_cam_mode mode;
};

enum { FSIN_NOMINAL_FPS_NUM = 104, FSIN_NOMINAL_FPS_DEN = 5 };

static int find_fsin(int flags)
{
    glob_t paths = {0};
    int fd = -1;
    if (!glob("/sys/bus/iio/devices/iio:device*/fsin_enable", 0, NULL, &paths) && paths.gl_pathc == 1)
        fd = open(paths.gl_pathv[0], flags | O_CLOEXEC);
    globfree(&paths);
    return fd;
}

static int set_fsin(int fd, const char *value)
{
    return lseek(fd, 0, SEEK_SET) < 0 || write(fd, value, 2) != 2 ? -1 : 0;
}

static int fail(char *error, int status, const char *reason)
{
    snprintf(error, TIDE_CAM_ERROR_SIZE, "%s", reason);
    return status;
}

int tide_backend_caps(tide_cam_caps *caps)
{
    static const tide_cam_mode modes[] = {{CAMERA_WIDTH, CAMERA_HEIGHT, TIDE_CAM_MONO8},
                                          {CAMERA_SMALL_WIDTH, CAMERA_SMALL_HEIGHT, TIDE_CAM_MONO8}};
    *caps = (tide_cam_caps){
        .camera_count = 1,
        .mode_count = sizeof(modes) / sizeof(modes[0]),
        .modes = modes,
        .sync_modes = 1u << TIDE_CAM_SYNC_NONE,
        .clock = TIDE_CAM_CLOCK_MONOTONIC,
        .timestamp_kind = TIDE_CAM_TIMESTAMP_VI_ARRIVAL,
        .free_run_fps_min = {CAMERA_FPS, 1},
        .free_run_fps_max = {CAMERA_FPS, 1},
        .free_run_fps_default = {CAMERA_FPS, 1},
    };
    int fd = find_fsin(O_RDONLY);
    if (fd >= 0) {
        close(fd);
        caps->sync_modes |= 1u << TIDE_CAM_SYNC_HARDWARE;
        caps->hardware_sync_fps = (tide_cam_rate){FSIN_NOMINAL_FPS_NUM, FSIN_NOMINAL_FPS_DEN};
    }
    return TIDE_CAM_OK;
}

int tide_backend_open(const tide_cam_config *config, tide_cam_backend **out, char *error)
{
    *out = NULL;
    if (config->jpeg_quality || config->right_inverted || config->allow_partial)
        return fail(error, TIDE_CAM_UNSUPPORTED,
                    "CV610 supports single-camera mono8 without stereo options");
    if (config->exposure_max_us < 10)
        return fail(error, TIDE_CAM_UNSUPPORTED, "CV610 exposure cap is shorter than one sensor line");

    tide_cam_backend *backend = calloc(1, sizeof(*backend));
    if (!backend)
        return fail(error, TIDE_CAM_NO_MEMORY, "Cannot allocate CV610 camera");
    backend->lock = open(CAMERA_LOCK, O_CREAT | O_NOFOLLOW | O_RDWR | O_CLOEXEC, 0600);
    if (backend->lock < 0) {
        free(backend);
        return fail(error, TIDE_CAM_IO, "Cannot open the TideSense Nano camera lock");
    }
    if (flock(backend->lock, LOCK_EX | LOCK_NB) < 0) {
        int status = errno == EWOULDBLOCK ? TIDE_CAM_BUSY : TIDE_CAM_IO;
        close(backend->lock);
        free(backend);
        return fail(error, status, "Cannot acquire the TideSense Nano camera lock");
    }

    backend->fsin = -1;
    if (config->sync == TIDE_CAM_SYNC_HARDWARE) {
        backend->fsin = find_fsin(O_RDWR);
        char enabled;
        if (backend->fsin < 0 || read(backend->fsin, &enabled, 1) != 1 || enabled != '0') {
            if (backend->fsin >= 0)
                close(backend->fsin);
            close(backend->lock);
            free(backend);
            return fail(error, TIDE_CAM_IO, "FSIN control unavailable or already enabled");
        }
    }
    struct camera_options options = {
        .width = config->mode.width,
        .height = config->mode.height,
        .exposure_max_us = config->exposure_max_us,
        .inverted = config->left_inverted,
        .external_trigger = backend->fsin >= 0,
    };
    backend->camera = camera_open_with_options(&options);
    if (!backend->camera) {
        if (backend->fsin >= 0)
            close(backend->fsin);
        close(backend->lock);
        free(backend);
        return fail(error, TIDE_CAM_IO, "Cannot start CV610 OV9281 capture; see MPP and sensor diagnostics");
    }
    if (backend->fsin >= 0) {
        if (set_fsin(backend->fsin, "1\n")) {
            tide_backend_close(backend, error);
            return fail(error, TIDE_CAM_IO, "Cannot enable the kernel FSIN generator");
        }
        backend->fsin_enabled = 1;
    }
    backend->queue = config->queue;
    backend->mode = config->mode;
    *out = backend;
    return TIDE_CAM_OK;
}

int tide_backend_read(tide_cam_backend *backend, tide_cam_frame_set *frames,
                      uint8_t *pixels, char *error)
{
    struct camera_frame frame;
    int status = camera_read_frame(backend->camera, pixels, &frame);
    if (status == CAMERA_FRAME_TIMEOUT)
        return TIDE_CAM_TIMEOUT;
    if (status != CAMERA_FRAME_OK)
        return fail(error, TIDE_CAM_IO, "Cannot read CV610 RAW10 frame");
    if (frame.timestamp_ns <= backend->previous_timestamp_ns)
        return fail(error, TIDE_CAM_DISCONTINUITY, "CV610 VI timestamp is invalid or moved backwards");
    const uint64_t period_limit = backend->fsin >= 0 ? 1500000000ull * FSIN_NOMINAL_FPS_DEN / FSIN_NOMINAL_FPS_NUM
                                                     : 1500000000ull / CAMERA_FPS;
    // CV610 VI counts two ticks per acquired frame, including across wrap.
    uint32_t ticks = backend->sequence ? frame.time_ref - backend->previous_time_ref : 2;
    if (!ticks || ticks % 2 || ticks > UINT32_MAX / 2)
        return fail(error, TIDE_CAM_DISCONTINUITY, "Invalid CV610 VI frame counter");
    uint32_t frame_step = ticks / 2;
    if (backend->sequence && backend->queue == TIDE_CAM_FIFO &&
        (frame_step != 1 || frame.timestamp_ns - backend->previous_timestamp_ns > period_limit))
        return fail(error, TIDE_CAM_DISCONTINUITY, "CV610 VI frame gap in FIFO capture");
    backend->sensor_sequence += frame_step;

    const uint64_t timestamp = frame.timestamp_ns;
    *frames = (tide_cam_frame_set){
        .sequence = ++backend->sequence,
        .timestamp_ns = timestamp,
        .camera_count = 1,
        .sync = backend->fsin >= 0 ? TIDE_CAM_SYNC_HARDWARE : TIDE_CAM_SYNC_NONE,
        .clock = TIDE_CAM_CLOCK_MONOTONIC,
        .timestamp_kind = TIDE_CAM_TIMESTAMP_VI_ARRIVAL,
        .frames = {{
            .camera_id = 0,
            .width = backend->mode.width,
            .height = backend->mode.height,
            .stride = backend->mode.width,
            .pixel_format = TIDE_CAM_MONO8,
            .data = pixels,
            .data_size = (uint64_t)backend->mode.width * backend->mode.height,
            .timestamp_ns = timestamp,
            .sensor_sequence = backend->sensor_sequence,
        }},
    };
    backend->previous_timestamp_ns = timestamp;
    backend->previous_time_ref = frame.time_ref;
    return TIDE_CAM_OK;
}

int tide_backend_encode_jpeg(tide_cam_backend *backend, tide_cam_jpeg_pair *pair, char *error)
{
    (void)backend;
    (void)pair;
    return fail(error, TIDE_CAM_UNSUPPORTED, "CV610 does not provide stereo JPEG");
}

int tide_backend_release_jpeg(tide_cam_backend *backend, char *error)
{
    (void)backend;
    return fail(error, TIDE_CAM_UNSUPPORTED, "CV610 does not provide stereo JPEG");
}

int tide_backend_stop(tide_cam_backend *backend, char *error)
{
    int fsin_failed = backend->fsin_enabled && set_fsin(backend->fsin, "0\n");
    if (!fsin_failed)
        backend->fsin_enabled = 0;
    if (camera_stop(backend->camera))
        return fail(error, TIDE_CAM_IO, "Cannot stop CV610 OV9281 streaming");
    if (fsin_failed)
        return fail(error, TIDE_CAM_IO, "Cannot disable the kernel FSIN generator");
    return TIDE_CAM_OK;
}

int tide_backend_close(tide_cam_backend *backend, char *error)
{
    if (!backend)
        return TIDE_CAM_OK;
    int status = tide_backend_stop(backend, error);
    camera_close(backend->camera);
    if (backend->fsin >= 0)
        close(backend->fsin);
    close(backend->lock);
    free(backend);
    return status;
}
