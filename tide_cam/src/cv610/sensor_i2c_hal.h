// SPDX-License-Identifier: Apache-2.0
#ifndef TIDESENSE_NANO_SENSOR_I2C_HAL_H
#define TIDESENSE_NANO_SENSOR_I2C_HAL_H

#include "ot_isp_define.h"

/* The SDK sensor module opens every bus from zero to I2C_MAX_NUM - 1.
 * Nano exposes only /dev/i2c-0. Keep the SoC's full ISP pipe count. */
#define I2C_MAX_NUM 1
#define ISP_MAX_DEV OT_ISP_MAX_PIPE_NUM

#endif
