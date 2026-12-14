// SPDX-License-Identifier: Apache-2.0
#ifndef TIDESENSE_NANO_CAMERA_ISP_H
#define TIDESENSE_NANO_CAMERA_ISP_H

#include <stdbool.h>
#include <stdint.h>

#include "ot_common_video.h"

struct camera;
struct camera_isp;

enum { CAMERA_ISP_DEFAULT_EXPOSURE_US = 500 };

int camera_isp_start_sensor(struct camera *camera, uint32_t max_exposure_us, bool external_trigger);
struct camera_isp *camera_isp_open(struct camera *camera, unsigned width, unsigned height,
                                   uint32_t exposure_max_us, bool external_trigger);
void camera_isp_close(struct camera_isp *isp);
int camera_isp_copy_luma(const ot_video_frame *frame, unsigned width, unsigned height,
                         bool inverted, uint8_t *pixels);

#endif
