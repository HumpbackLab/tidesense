// SPDX-License-Identifier: Apache-2.0
#include "camera.h"
#include "camera_isp.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ss_mpi_ae.h"
#include "ss_mpi_awb.h"
#include "ss_mpi_isp.h"
#include "ss_mpi_sys.h"
#include "ss_mpi_sys_mem.h"
#include "ss_mpi_vi.h"

enum {
    SENSOR_ID = 9281,
    SENSOR_I2C_WRITE_ADDR = 0xe0,
    SENSOR_LINE_NS = 9100,
    SENSOR_FREE_RUN_LINES = 0x71e,
    SENSOR_FSIN_LINES = 0x38e,
    SENSOR_EXPOSURE_MARGIN = 12,
    SENSOR_INITIAL_LINES = 0x282,
    SENSOR_GAIN_MIN = 0x10,
    SENSOR_GAIN_MAX = 0xff,
    SENSOR_GAIN_SCALE = 64,
    SENSOR_BLACK_LEVEL = 16 << 6,
    FSIN_ISP_FPS = 20,
    UNITY_Q8 = 0x100,
    UNITY_Q10 = 0x400,
};

enum isp_stage {
    ISP_CHANNEL_ENABLED = 1,
    ISP_SENSOR_REGISTERED,
    ISP_AE_SENSOR_REGISTERED,
    ISP_AWB_SENSOR_REGISTERED,
    ISP_AE_REGISTERED,
    ISP_AWB_REGISTERED,
    ISP_MEMORY_READY,
    ISP_THREAD_STARTED,
};

struct camera_isp {
    struct camera *camera;
    bool external_trigger, sensor_started;
    unsigned fps, frame_lines, max_exposure_us;
    unsigned max_exposure_lines, initial_exposure_lines, exposure_lines, analog_gain;
    unsigned last_exposure_lines, last_analog_gain;
    enum isp_stage stage;
    pthread_t thread;
};

/* MPP callbacks only receive the pipe ID. The SDK owner and pipe 0 are
 * exclusive to one Nano camera, and this pointer outlives the ISP thread. */
static struct camera_isp *active_isp;
static ot_isp_3a_alg_lib ae_lib = {.id = 0, .lib_name = OT_AE_LIB_NAME};
static ot_isp_3a_alg_lib awb_lib = {.id = 0, .lib_name = OT_AWB_LIB_NAME};

static int check_mpp(const char *operation, td_s32 result)
{
    if (result == TD_SUCCESS)
        return 0;
    fprintf(stderr, "%s: 0x%08x\n", operation, (unsigned)result);
    return -1;
}

#define MPP(call) check_mpp(#call, (call))

static unsigned min_unsigned(unsigned a, unsigned b)
{
    return a < b ? a : b;
}

static void sensor_init(ot_vi_pipe pipe)
{
    (void)pipe;
    struct camera_isp *isp = active_isp;
    /* The SDK sensor init hook has no return value. Check its result before
     * starting the ISP worker, including the case where the hook was skipped. */
    if (!isp->sensor_started)
        isp->sensor_started = camera_isp_start_sensor(isp->camera, isp->max_exposure_us,
                                                      isp->external_trigger) == 0;
}

static void sensor_pixel_detect(ot_vi_pipe pipe, td_bool enable)
{
    /* This driver does not switch the sensor to a calibration mode. */
    (void)pipe;
    (void)enable;
}

static td_s32 sensor_isp_defaults(ot_vi_pipe pipe, ot_isp_cmos_default *defaults)
{
    (void)pipe;
    memset(defaults, 0, sizeof(*defaults));
    defaults->sns_max_resolution.max_width = CAMERA_WIDTH;
    defaults->sns_max_resolution.max_height = CAMERA_HEIGHT;
    defaults->sns_mode.sns_id = SENSOR_ID;
    return TD_SUCCESS;
}

static td_s32 sensor_black_level(ot_vi_pipe pipe, ot_isp_cmos_black_level *level)
{
    (void)pipe;
    memset(level, 0, sizeof(*level));
    level->black_level_mode = OT_ISP_BLACK_LEVEL_MODE_AUTO;
    level->auto_attr.update = TD_TRUE;
    /* The recorder's RAW path uses the same nominal 16/255 black level.
     * MPP expresses the sensor offset in its 14-bit ISP domain. */
    for (unsigned c = 0; c < OT_ISP_BAYER_CHN_NUM; ++c)
        level->auto_attr.black_level[0][c] = SENSOR_BLACK_LEVEL;
    return TD_SUCCESS;
}

static td_s32 sensor_registers(ot_vi_pipe pipe, ot_isp_sns_regs_info *registers)
{
    (void)pipe;
    struct camera_isp *isp = active_isp;
    unsigned exposure = isp->exposure_lines << 4;
    bool update_exposure = !registers->config || isp->last_exposure_lines != isp->exposure_lines;
    bool update_gain = !registers->config || isp->last_analog_gain != isp->analog_gain;
    const unsigned addresses[] = {0x3500, 0x3501, 0x3502, 0x3509};
    const unsigned values[] = {exposure >> 16, (exposure >> 8) & 0xff, exposure & 0xff, isp->analog_gain};

    memset(registers, 0, sizeof(*registers));
    registers->sns_type = OT_ISP_SNS_TYPE_I2C;
    registers->com_bus.i2c_dev = 0;
    registers->cfg2_valid_delay_max = 2;
    registers->reg_num = sizeof(addresses) / sizeof(addresses[0]);
    for (unsigned i = 0; i < registers->reg_num; ++i) {
        registers->i2c_data[i] = (ot_isp_i2c_data){
            .update = i < 3 ? update_exposure : update_gain,
            .dev_addr = SENSOR_I2C_WRITE_ADDR,
            .reg_addr = addresses[i],
            .addr_byte_num = 2,
            .data = values[i],
            .data_byte_num = 1,
        };
    }
    isp->last_exposure_lines = isp->exposure_lines;
    isp->last_analog_gain = isp->analog_gain;
    return TD_SUCCESS;
}

static td_s32 sensor_ae_defaults(ot_vi_pipe pipe, ot_isp_ae_sensor_default *defaults)
{
    (void)pipe;
    const struct camera_isp *isp = active_isp;
    *defaults = (ot_isp_ae_sensor_default){
        .ae_compensation = 48,
        .lines_per500ms = 500000000 / SENSOR_LINE_NS,
        .flicker_freq = 50 * UNITY_Q8,
        .fps = isp->fps,
        .hmax_times = SENSOR_LINE_NS,
        .init_exposure = isp->initial_exposure_lines * UNITY_Q10,
        .init_int_time = isp->initial_exposure_lines,
        .init_again = UNITY_Q10,
        .init_dgain = UNITY_Q10,
        .init_isp_dgain = UNITY_Q10,
        .full_lines_std = isp->frame_lines,
        .full_lines_max = isp->frame_lines,
        .full_lines = isp->frame_lines,
        .max_int_time = isp->max_exposure_lines,
        .min_int_time = 1,
        .max_int_time_target = isp->max_exposure_lines,
        .min_int_time_target = 1,
        .int_time_accu = {OT_ISP_AE_ACCURACY_LINEAR, 1.0f, 0.0f},
        .max_again = SENSOR_GAIN_MAX * SENSOR_GAIN_SCALE,
        .min_again = UNITY_Q10,
        .max_again_target = SENSOR_GAIN_MAX * SENSOR_GAIN_SCALE,
        .min_again_target = UNITY_Q10,
        .again_accu = {OT_ISP_AE_ACCURACY_TABLE, 1.0f / SENSOR_GAIN_MIN, 0.0f},
        .max_dgain = UNITY_Q10,
        .min_dgain = UNITY_Q10,
        .max_dgain_target = UNITY_Q10,
        .min_dgain_target = UNITY_Q10,
        /* The linear step is in gain units, while the fixed 1x limits are Q10. */
        .dgain_accu = {OT_ISP_AE_ACCURACY_LINEAR, 1.0f / UNITY_Q10, 0.0f},
        .max_isp_dgain_target = 8 * UNITY_Q8,
        .min_isp_dgain_target = UNITY_Q8,
        .isp_dgain_shift = 8,
        .ae_exp_mode = OT_ISP_AE_EXP_HIGHLIGHT_PRIOR,
        .iso_cal_coef = UNITY_Q8,
        .ae_run_interval = 1,
    };
    return TD_SUCCESS;
}

static void sensor_exposure_update(ot_vi_pipe pipe, td_u32 lines)
{
    (void)pipe;
    active_isp->exposure_lines = lines ? min_unsigned(lines, active_isp->max_exposure_lines) : 1;
}

static void sensor_gain_quantize(ot_vi_pipe pipe, td_u32 *linear, td_u32 *reg)
{
    (void)pipe;
    unsigned gain = *linear / SENSOR_GAIN_SCALE;
    *reg = gain < SENSOR_GAIN_MIN ? SENSOR_GAIN_MIN : min_unsigned(gain, SENSOR_GAIN_MAX);
    *linear = *reg * SENSOR_GAIN_SCALE;
}

static void sensor_gain_update(ot_vi_pipe pipe, td_u32 again, td_u32 dgain)
{
    (void)pipe;
    (void)dgain;
    active_isp->analog_gain = again < SENSOR_GAIN_MIN ? SENSOR_GAIN_MIN : min_unsigned(again, SENSOR_GAIN_MAX);
}

static td_s32 sensor_awb_defaults(ot_vi_pipe pipe, ot_isp_awb_sensor_default *defaults)
{
    (void)pipe;
    *defaults = (ot_isp_awb_sensor_default){
        .wb_ref_temp = 5000,
        .gain_offset = {UNITY_Q8, UNITY_Q8, UNITY_Q8, UNITY_Q8},
        /* The SDK validates the unused curve even with manual white balance. */
        .wb_para = {0, 0, 0, 1, 128, 0},
        .init_rgain = UNITY_Q8,
        .init_ggain = UNITY_Q8,
        .init_bgain = UNITY_Q8,
        .init_ccm = {UNITY_Q8, 0, 0, 0, UNITY_Q8, 0, 0, 0, UNITY_Q8},
        .awb_run_interval = 1,
    };
    return TD_SUCCESS;
}

static int register_sensor(struct camera_isp *isp)
{
    ot_isp_sns_attr_info sensor = {.sns_id = SENSOR_ID};
    const ot_isp_sns_register callbacks = {.sns_exp = {
        .pfn_cmos_sns_init = sensor_init,
        .pfn_cmos_get_isp_default = sensor_isp_defaults,
        .pfn_cmos_get_isp_black_level = sensor_black_level,
        .pfn_cmos_get_sns_reg_info = sensor_registers,
        .pfn_cmos_set_pixel_detect = sensor_pixel_detect,
    }};
    ot_isp_ae_sensor_register ae_callbacks = {.sns_exp = {
        .pfn_cmos_get_ae_default = sensor_ae_defaults,
        .pfn_cmos_inttime_update = sensor_exposure_update,
        .pfn_cmos_again_calc_table = sensor_gain_quantize,
        .pfn_cmos_gains_update = sensor_gain_update,
    }};
    ot_isp_awb_sensor_register awb_callbacks = {.sns_exp = {
        .pfn_cmos_get_awb_default = sensor_awb_defaults,
    }};

    if (MPP(ss_mpi_isp_sensor_reg_callback(0, &sensor, &callbacks)))
        return -1;
    isp->stage = ISP_SENSOR_REGISTERED;
    if (MPP(ss_mpi_ae_sensor_reg_callback(0, &ae_lib, &sensor, &ae_callbacks)))
        return -1;
    isp->stage = ISP_AE_SENSOR_REGISTERED;
    if (MPP(ss_mpi_awb_sensor_reg_callback(0, &awb_lib, &sensor, &awb_callbacks)))
        return -1;
    isp->stage = ISP_AWB_SENSOR_REGISTERED;
    if (MPP(ss_mpi_ae_register(0, &ae_lib)))
        return -1;
    isp->stage = ISP_AE_REGISTERED;
    if (MPP(ss_mpi_awb_register(0, &awb_lib)))
        return -1;
    isp->stage = ISP_AWB_REGISTERED;
    return 0;
}

static int configure_mono(const struct camera_isp *isp)
{
    ot_isp_exposure_attr exposure;
    ot_isp_wb_attr wb;
    ot_isp_csc_attr csc;
    ot_isp_gamma_attr gamma;
    ot_isp_sharpen_attr sharpen;
    if (MPP(ss_mpi_isp_get_exposure_attr(0, &exposure)) ||
        MPP(ss_mpi_isp_get_wb_attr(0, &wb)) ||
        MPP(ss_mpi_isp_get_csc_attr(0, &csc)) ||
        MPP(ss_mpi_isp_get_gamma_attr(0, &gamma)) ||
        MPP(ss_mpi_isp_get_sharpen_attr(0, &sharpen)))
        return -1;

    exposure.bypass = TD_FALSE;
    exposure.op_type = OT_OP_MODE_AUTO;
    exposure.auto_attr.exp_time_range.max = isp->max_exposure_us;
    exposure.auto_attr.exp_time_range.min = (SENSOR_LINE_NS + 999) / 1000;
    exposure.auto_attr.antiflicker.enable = TD_FALSE;
    wb.op_type = OT_OP_MODE_MANUAL;
    wb.manual_attr = (ot_isp_mwb_attr){UNITY_Q8, UNITY_Q8, UNITY_Q8, UNITY_Q8};
    csc.limited_range_en = TD_FALSE;
    csc.satu = 0;
    gamma.enable = TD_TRUE;
    gamma.curve_type = OT_ISP_GAMMA_CURVE_DEFAULT;
    /* At short exposures, sharpening amplifies high-gain noise around tag edges. */
    sharpen.enable = TD_FALSE;
    return MPP(ss_mpi_isp_set_exposure_attr(0, &exposure)) ||
           MPP(ss_mpi_isp_set_wb_attr(0, &wb)) ||
           MPP(ss_mpi_isp_set_csc_attr(0, &csc)) ||
           MPP(ss_mpi_isp_set_gamma_attr(0, &gamma)) ||
           MPP(ss_mpi_isp_set_sharpen_attr(0, &sharpen));
}

static void *run_isp(void *unused)
{
    (void)unused;
    MPP(ss_mpi_isp_run(0));
    return NULL;
}

struct camera_isp *camera_isp_open(struct camera *camera, unsigned width, unsigned height,
                                   uint32_t exposure_max_us, bool external_trigger)
{
    if (active_isp)
        return NULL;
    struct camera_isp *isp = calloc(1, sizeof(*isp));
    if (!isp)
        return NULL;
    active_isp = isp;
    isp->camera = camera;
    isp->external_trigger = external_trigger;
    isp->fps = external_trigger ? FSIN_ISP_FPS : CAMERA_FPS;
    isp->frame_lines = external_trigger ? SENSOR_FSIN_LINES : SENSOR_FREE_RUN_LINES;
    isp->max_exposure_us = exposure_max_us;
    isp->max_exposure_lines = min_unsigned((uint64_t)isp->max_exposure_us * 1000 / SENSOR_LINE_NS,
                                          isp->frame_lines - SENSOR_EXPOSURE_MARGIN);
    if (!isp->max_exposure_lines) {
        fputs("OV9281 exposure cap is shorter than one sensor line\n", stderr);
        goto fail;
    }
    isp->initial_exposure_lines = min_unsigned(isp->max_exposure_lines, SENSOR_INITIAL_LINES);
    isp->exposure_lines = isp->initial_exposure_lines;
    isp->analog_gain = SENSOR_GAIN_MIN;
    const ot_vi_chn_attr channel = {
        .size = {width, height},
        .pixel_format = OT_PIXEL_FORMAT_YVU_SEMIPLANAR_420,
        .dynamic_range = OT_DYNAMIC_RANGE_SDR8,
        .video_format = OT_VIDEO_FORMAT_LINEAR,
        .compress_mode = OT_COMPRESS_MODE_NONE,
        .depth = 2,
        .frame_rate_ctrl = {-1, -1},
    };
    if (MPP(ss_mpi_vi_set_chn_attr(0, 0, &channel)) || MPP(ss_mpi_vi_enable_chn(0, 0)))
        goto fail;
    isp->stage = ISP_CHANNEL_ENABLED;
    const ot_3dnr_attr nr = {
        .enable = TD_FALSE,
        .compress_mode = OT_COMPRESS_MODE_FRAME,
        .nr_type = OT_NR_TYPE_VIDEO_NORM,
        .nr_motion_mode = OT_NR_MOTION_MODE_NORM,
    };
    if (MPP(ss_mpi_vi_set_pipe_3dnr_attr(0, &nr)))
        goto fail;
    ot_isp_ctrl_param ctrl = {0};
    if (register_sensor(isp) || MPP(ss_mpi_isp_get_ctrl_param(0, &ctrl)))
        goto fail;
    ctrl.isp_run_wakeup_select = OT_ISP_RUN_WAKEUP_FE_START;
    ctrl.quick_start_en = TD_FALSE;
    if (MPP(ss_mpi_isp_set_ctrl_param(0, &ctrl)) || MPP(ss_mpi_isp_mem_init(0)))
        goto fail;
    isp->stage = ISP_MEMORY_READY;
    const ot_isp_pub_attr pub = {
        .wnd_rect = {0, 0, width, height},
        .sns_size = {width, height},
        .frame_rate = isp->fps,
        .bayer_format = OT_ISP_BAYER_RGGB,
        .wdr_mode = OT_WDR_MODE_NONE,
    };
    if (MPP(ss_mpi_isp_set_pub_attr(0, &pub)) || MPP(ss_mpi_isp_init(0)))
        goto fail;
    if (!isp->sensor_started) {
        fputs("ISP did not start the OV9281 sensor\n", stderr);
        goto fail;
    }
    if (configure_mono(isp))
        goto fail;
    int error = pthread_create(&isp->thread, NULL, run_isp, NULL);
    if (error) {
        fprintf(stderr, "Cannot start CV610 ISP thread: %s\n", strerror(error));
        goto fail;
    }
    isp->stage = ISP_THREAD_STARTED;
    return isp;

fail:
    camera_isp_close(isp);
    return NULL;
}

void camera_isp_close(struct camera_isp *isp)
{
    if (!isp)
        return;
    if (isp->stage >= ISP_MEMORY_READY)
        MPP(ss_mpi_isp_exit(0));
    if (isp->stage >= ISP_THREAD_STARTED)
        pthread_join(isp->thread, NULL);
    if (isp->stage >= ISP_AWB_REGISTERED)
        ss_mpi_awb_unregister(0, &awb_lib);
    if (isp->stage >= ISP_AE_REGISTERED)
        ss_mpi_ae_unregister(0, &ae_lib);
    if (isp->stage >= ISP_AWB_SENSOR_REGISTERED)
        ss_mpi_awb_sensor_unreg_callback(0, &awb_lib, SENSOR_ID);
    if (isp->stage >= ISP_AE_SENSOR_REGISTERED)
        ss_mpi_ae_sensor_unreg_callback(0, &ae_lib, SENSOR_ID);
    if (isp->stage >= ISP_SENSOR_REGISTERED)
        ss_mpi_isp_sensor_unreg_callback(0, SENSOR_ID);
    if (isp->stage >= ISP_CHANNEL_ENABLED)
        MPP(ss_mpi_vi_disable_chn(0, 0));
    active_isp = NULL;
    free(isp);
}

int camera_isp_copy_luma(const ot_video_frame *frame, unsigned width, unsigned height,
                         bool inverted, uint8_t *pixels)
{
    unsigned stride = frame->stride[0];
    if (!height || frame->width != width || frame->height != height || stride < width ||
        stride > UINT32_MAX / height || !frame->phys_addr[0] ||
        frame->pixel_format != OT_PIXEL_FORMAT_YVU_SEMIPLANAR_420 ||
        frame->compress_mode != OT_COMPRESS_MODE_NONE ||
        frame->video_format != OT_VIDEO_FORMAT_LINEAR) {
        fputs("Unexpected CV610 ISP luma frame format\n", stderr);
        return -1;
    }
    unsigned size = stride * height;
    const uint8_t *luma = ss_mpi_sys_mmap(frame->phys_addr[0], size);
    if (!luma) {
        fputs("Cannot map CV610 ISP luma frame\n", stderr);
        return -1;
    }
    for (unsigned y = 0; y < height; ++y) {
        const uint8_t *src = luma + y * stride;
        uint8_t *dst = pixels + (inverted ? height - 1 - y : y) * width;
        if (!inverted) {
            memcpy(dst, src, width);
        } else {
            for (unsigned x = 0; x < width; ++x)
                dst[width - 1 - x] = src[x];
        }
    }
    return MPP(ss_mpi_sys_munmap((void *)luma, size));
}
