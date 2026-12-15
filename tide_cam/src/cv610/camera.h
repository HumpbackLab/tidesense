// SPDX-License-Identifier: Apache-2.0
#ifndef TIDESENSE_NANO_CAMERA_H
#define TIDESENSE_NANO_CAMERA_H

#include <stdint.h>

enum {
    CAMERA_WIDTH = 1280, CAMERA_HEIGHT = 800, CAMERA_FPS = 60,
    CAMERA_SMALL_WIDTH = 640, CAMERA_SMALL_HEIGHT = 400,
};
enum { CAMERA_FRAME_OK = 0, CAMERA_FRAME_ERROR = -1, CAMERA_FRAME_TIMEOUT = 1 };

struct camera;

struct camera_options {
    unsigned width, height;
    uint32_t exposure_max_us;
    int inverted;
    int external_trigger;
};

struct camera_frame {
    uint64_t timestamp_ns;
    uint32_t time_ref;
};

struct camera *camera_open(void);
struct camera *camera_open_with_options(const struct camera_options *options);
int camera_read(struct camera *camera, uint8_t *pixels);
int camera_read_frame(struct camera *camera, uint8_t *pixels,
                      struct camera_frame *info);
int camera_stop(struct camera *camera);
void camera_close(struct camera *camera);

#endif
