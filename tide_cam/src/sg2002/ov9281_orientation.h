#ifndef TIDE_CAM_OV9281_ORIENTATION_H
#define TIDE_CAM_OV9281_ORIENTATION_H

#include "ov9281_cmos_ex.h"

/* OV9281 datasheet §4.1: bit 2 selects vertical flip and horizontal mirror.
 * Preserve the timing and binning bits from the selected sensor mode. */
static inline int ov9281_invert(VI_PIPE pipe)
{
    int flip = ov9281_read_register(pipe, 0x3820);
    int mirror = ov9281_read_register(pipe, 0x3821);
    if (flip < 0 || mirror < 0) return CVI_FAILURE;
    if (ov9281_write_register(pipe, 0x3820, flip | 0x04) != CVI_SUCCESS)
        return CVI_FAILURE;
    return ov9281_write_register(pipe, 0x3821, mirror | 0x04);
}

#endif
