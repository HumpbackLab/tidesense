// SPDX-License-Identifier: Apache-2.0
#define _GNU_SOURCE
#include "camera.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "osal_uds.h"
#include "ot_mipi_rx.h"
#include "ot_osal_user.h"
#include "sdk_module_init.h"
#include "ss_mpi_sys.h"
#include "ss_mpi_sys_mem.h"
#include "ss_mpi_vb.h"
#include "ss_mpi_vi.h"

#ifdef TIDE_CAM_CV610_ISP
#include "camera_isp.h"
#include "ot_buffer.h"
#endif

#define SENSOR_DEVICE "/sys/bus/i2c/devices/0-0070/driver"
#define SENSOR_DRIVER "/sys/bus/i2c/drivers/ov9282"
#define SENSOR_CLOCK_REG 0x11018440u
#define SENSOR_RESET_BITS 0x03u
#define SENSOR_CLOCK_MASK 0xf000u
#define SENSOR_CLOCK_24MHZ 0x4010u
#define SENSOR_ADDRESS 0x70

static bool in_nano_board(void)
{
    static const char board[] = "tidesense,tidesense-nano";
    FILE *file = fopen("/proc/device-tree/compatible", "rb");
    if (!file)
        return false;
    char compatible[256];
    size_t size = fread(compatible, 1, sizeof(compatible), file);
    fclose(file);
    for (size_t pos = 0; pos < size;) {
        size_t length = strnlen(compatible + pos, size - pos);
        if (length == sizeof(board) - 1 && pos + length < size &&
            memcmp(compatible + pos, board, sizeof(board)) == 0)
            return true;
        pos += length + 1;
    }
    return false;
}

static const struct {
    unsigned offset;
    uint32_t value;
} camera_pins[] = {
    {0x84, 0x1211}, /* SENSOR0_CLK */
    {0x8c, 0x1115}, /* SENSOR0_RSTN */
    {0x98, 0x1135}, /* I2C0_SDA */
    {0x9c, 0x1135}, /* I2C0_SCL */
};

struct camera {
    volatile uint32_t *pins;
    volatile uint32_t *clock_page;
    uint32_t saved_clock;
    uint32_t saved_pins[sizeof(camera_pins) / sizeof(camera_pins[0])];
    bool pins_configured;
    bool restore_binding;
    bool sensor_detected;
    bool streaming;
    bool inverted;
    unsigned width, height;
    uint64_t pts_anchor_us;
    uint64_t monotonic_anchor_ns;
    int i2c;
    int mipi;
    bool mipi_clock;
    bool sdk_server;
#ifdef TIDE_CAM_CV610_IVE
    bool ive_started;
#endif
#ifdef TIDE_CAM_CV610_ISP
    struct camera_isp *isp;
#endif
    size_t module_count;
    enum { NO_PIPE, VB_READY, SYS_READY, DEV_READY, BOUND, PIPE_CREATED, PIPE_RUNNING } pipe_state;
};

static int check_mpp(const char *operation, td_s32 code)
{
    if (code == TD_SUCCESS)
        return 0;
    fprintf(stderr, "%s: 0x%08x\n", operation, (unsigned int)code);
    return -1;
}

#define MPP(operation) check_mpp(#operation, (operation))

static td_s32 init_base(void)
{
    return ot_base_mod_init(TD_FALSE);
}

static td_s32 init_sys(void)
{
    return ot_sys_mod_init(0);
}

static td_s32 init_vgs(void)
{
    vgs_module_params_s params = {
#ifdef TIDE_CAM_CV610_ISP
        .max_vgs_job = 64,
        .max_vgs_task = 200,
        .max_vgs_node = 200,
        .max_vgs_ver_split_handle = 5,
#else
        .max_vgs_job = 8,
        .max_vgs_task = 32,
        .max_vgs_node = 32,
        .max_vgs_ver_split_handle = 2,
#endif
    };
    return ot_vgs_mod_init(&params);
}

static const struct {
    const char *name;
    td_s32 (*init)(void);
    void (*exit)(void);
} sdk_modules[] = {
    {"osal", osal_init, osal_exit},
    {"base", init_base, ot_base_mod_exit},
    {"vb", ot_vb_mod_init, ot_vb_mod_exit},
    {"vca", ot_vca_mod_init, ot_vca_mod_exit},
    {"sys", init_sys, ot_sys_mod_exit},
    {"pm", ot_pm_mod_init, ot_pm_mod_exit},
    {"vgs", init_vgs, ot_vgs_mod_exit},
    {"vpp", vpp_mod_init, vpp_mod_exit},
    {"vpss", ot_vpss_mod_init, ot_vpss_mod_exit},
    {"vi", ot_vi_mod_init, ot_vi_mod_exit},
    {"isp", ot_isp_mod_init, ot_isp_mod_exit},
#ifdef TIDE_CAM_CV610_ISP
    {"sensor_i2c", ot_i2c_module_init, ot_i2c_module_exit},
#endif
};

static int asset_path(char path[PATH_MAX], const char *relative)
{
    const char *prefix = getenv("TIDE_CAM_CV610_PREFIX");
    int length = snprintf(path, PATH_MAX, "%s/%s", prefix && *prefix ? prefix : "/usr", relative);
    if (length < 0 || length >= PATH_MAX) {
        fputs("TideSense camera asset path is too long\n", stderr);
        return -1;
    }
    return 0;
}

static int load_mpp(void)
{
    char loader[PATH_MAX];
    if (asset_path(loader, "libexec/tidesense-nano/load-mpp"))
        return -1;
    int status;
    pid_t result;
    pid_t child = fork();

    if (child < 0) {
        perror("fork MPP loader");
        return -1;
    }
    if (child == 0) {
        execl(loader, loader, (char *)NULL);
        perror(loader);
        _exit(127);
    }
    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    if (result < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fputs("Could not load the TideSense Nano MPP kernel modules\n", stderr);
        return -1;
    }
    return 0;
}

static int start_sdk(struct camera *camera)
{
    for (; camera->module_count < sizeof(sdk_modules) / sizeof(sdk_modules[0]); ++camera->module_count) {
        size_t index = camera->module_count;
        if (check_mpp(sdk_modules[index].name, sdk_modules[index].init()))
            return -1;
    }
#ifdef TIDE_CAM_CV610_IVE
    if (getenv("TIDE_CAM_CV610_IVE")) {
        ive_module_params_s params = {.power_save_en = 1, .mod_node_num = OT_IVE_DEFAULT_NODE_NUM};
        if (MPP(ot_ive_mod_init(&params)))
            return -1;
        camera->ive_started = true;
    }
#endif
    if (MPP(osal_uds_server_start()))
        return -1;
    camera->sdk_server = true;
    return MPP(osal_uds_client_init());
}

static int check_sdk_idle(void)
{
    struct sockaddr_un address = {.sun_family = AF_UNIX, .sun_path = OSAL_UDS_SOCKET_PATH};
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        perror("MPP SDK socket");
        return -1;
    }
    int result = connect(fd, (struct sockaddr *)&address, sizeof(address));
    int error = errno;
    close(fd);
    if (result < 0 && (error == ENOENT || error == ECONNREFUSED))
        return 0;
    fputs("Camera is in use or the MPP SDK socket is unavailable\n", stderr);
    return -1;
}

static int sensor_binding(const char *path)
{
    static const char device[] = "0-0070";
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        perror(path);
        return -1;
    }
    ssize_t written = write(fd, device, sizeof(device) - 1);
    if (written != sizeof(device) - 1)
        perror(path);
    close(fd);
    return written == sizeof(device) - 1 ? 0 : -1;
}

static int release_sensor_driver(struct camera *camera)
{
    char target[256];
    ssize_t length = readlink(SENSOR_DEVICE, target, sizeof(target) - 1);
    if (length < 0) {
        if (errno == ENOENT)
            return 0;
        perror(SENSOR_DEVICE);
        return -1;
    }
    target[length] = '\0';
    const char *name = strrchr(target, '/');
    if (strcmp(name ? name + 1 : target, "ov9282") != 0) {
        fputs("I2C0 device 0x70 is owned by an unexpected driver\n", stderr);
        return -1;
    }
    if (sensor_binding(SENSOR_DRIVER "/unbind"))
        return -1;
    camera->restore_binding = true;
    return 0;
}

static void wait_for_sensor(void)
{
    struct timespec delay = {.tv_nsec = 20000000};
    while (nanosleep(&delay, &delay) < 0 && errno == EINTR) {}
}

static volatile uint32_t *clock_register(struct camera *camera)
{
    return camera->clock_page + (SENSOR_CLOCK_REG & 0xfffu) / sizeof(uint32_t);
}

static int camera_pins_open(struct camera *camera)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) {
        perror("/dev/mem");
        return -1;
    }
    camera->pins = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x17940000);
    camera->clock_page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, SENSOR_CLOCK_REG & ~0xfffu);
    close(fd);
    if (camera->pins == MAP_FAILED || camera->clock_page == MAP_FAILED) {
        perror("map SENSOR0 registers");
        return -1;
    }

    volatile uint32_t *clock = clock_register(camera);
    camera->saved_clock = *clock;
    uint32_t config = (camera->saved_clock & ~(SENSOR_CLOCK_MASK | SENSOR_RESET_BITS)) |
                      SENSOR_CLOCK_24MHZ;
    *clock = config | SENSOR_RESET_BITS;
    for (size_t i = 0; i < sizeof(camera_pins) / sizeof(camera_pins[0]); ++i) {
        volatile uint32_t *pin = camera->pins + camera_pins[i].offset / sizeof(uint32_t);
        camera->saved_pins[i] = *pin;
        *pin = camera_pins[i].value;
    }
    camera->pins_configured = true;
    wait_for_sensor();
    *clock = config;
    wait_for_sensor();
    return 0;
}

static void camera_pins_close(struct camera *camera)
{
    if (camera->pins_configured) {
        volatile uint32_t *clock = clock_register(camera);
        *clock |= SENSOR_RESET_BITS;
        for (size_t i = 0; i < sizeof(camera_pins) / sizeof(camera_pins[0]); ++i)
            camera->pins[camera_pins[i].offset / sizeof(uint32_t)] = camera->saved_pins[i];
        *clock = camera->saved_clock;
    }
    if (camera->pins != MAP_FAILED)
        munmap((void *)camera->pins, 4096);
    if (camera->clock_page != MAP_FAILED)
        munmap((void *)camera->clock_page, 4096);
}

static int sensor_transfer(int fd, struct i2c_msg *messages, uint32_t count)
{
    struct i2c_rdwr_ioctl_data request = {.msgs = messages, .nmsgs = count};
    if (ioctl(fd, I2C_RDWR, &request) == (int)count)
        return 0;
    perror("OV9281 I2C transfer");
    return -1;
}

static int sensor_write(int fd, unsigned address, unsigned value)
{
    uint8_t data[] = {address >> 8, address, value};
    struct i2c_msg message = {.addr = SENSOR_ADDRESS, .len = sizeof(data), .buf = data};
    return sensor_transfer(fd, &message, 1);
}

static int sensor_limit_exposure(int fd, uint32_t max_us)
{
    /* This mode uses a 1456-pixel line at 160 MHz and a 0x282-line table exposure. */
    uint64_t lines = (uint64_t)max_us * 160 / 1456;
    if (lines >= 0x282)
        return 0;
    if (!lines)
        return -1;
    unsigned value = (unsigned)lines << 4;
    return sensor_write(fd, 0x3500, value >> 16) ||
           sensor_write(fd, 0x3501, value >> 8) ||
           sensor_write(fd, 0x3502, value);
}

static int sensor_arm_fsin(int fd)
{
    /* OV9281 snapshot mode. Leave software standby asserted while the
     * sensor acquires one RAW frame per rising edge on its FSIN input. */
    static const struct { uint16_t reg; uint8_t value; } settings[] = {
        {0x3006, 0x0c}, {0x3027, 0x00}, {0x3666, 0x00}, {0x3823, 0x00},
        {0x3030, 0x04}, {0x303f, 0x01},
        {0x302c, 0x00}, {0x302d, 0x00}, {0x302e, 0x00}, {0x302f, 0x7f},
        {0x4f00, 0x01}, {0x380e, 0x03}, {0x380f, 0x8e},
    };
    for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i)
        if (sensor_write(fd, settings[i].reg, settings[i].value))
            return -1;
    return 0;
}

static int sensor_select_small_mode(int fd)
{
    /* Full-field 640x400 sub-sampling as in the Sophpi OV9281 mode. Keep
     * Nano's RAW10 link and line timing. The sensor is still in standby. */
    static const struct { uint16_t reg; uint8_t value; } settings[] = {
        {0x3778, 0x10}, {0x3808, 0x02}, {0x3809, 0x80}, {0x380a, 0x01}, {0x380b, 0x90},
        {0x3811, 0x04}, {0x3813, 0x04}, {0x3814, 0x31}, {0x3815, 0x22}, {0x3820, 0x60}, {0x3821, 0x01},
        {0x4008, 0x02}, {0x4009, 0x05}, {0x400d, 0x03}, {0x4507, 0x03}, {0x4509, 0x80},
    };
    for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i)
        if (sensor_write(fd, settings[i].reg, settings[i].value))
            return -1;
    return 0;
}

static int sensor_prepare(struct camera *camera)
{
    char mode_path[PATH_MAX];
    if (asset_path(mode_path, "share/tidesense-nano/ov9281-1280x800.regs"))
        return -1;
    uint8_t address[] = {0x30, 0x0a};
    uint8_t id[2];
    struct i2c_msg messages[] = {
        {.addr = SENSOR_ADDRESS, .len = sizeof(address), .buf = address},
        {.addr = SENSOR_ADDRESS, .flags = I2C_M_RD, .len = sizeof(id), .buf = id},
    };
    camera->i2c = open("/dev/i2c-0", O_RDWR | O_CLOEXEC);
    if (camera->i2c < 0) {
        perror("/dev/i2c-0");
        return -1;
    }
    if (sensor_transfer(camera->i2c, messages, 2))
        return -1;
    if (id[0] != 0x92 || id[1] != 0x81) {
        fprintf(stderr, "Expected OV9281 at I2C0 address 0x70, found %02x%02x\n", id[0], id[1]);
        return -1;
    }
    camera->sensor_detected = true;

    FILE *mode = fopen(mode_path, "r");
    if (!mode) {
        perror(mode_path);
        return -1;
    }
    int result = sensor_write(camera->i2c, 0x0100, 0);
    char line[160];
    while (result == 0 && fgets(line, sizeof(line), mode)) {
        unsigned reg, value;
        if (line[0] == '#')
            continue;
        if (sscanf(line, "%4x %2x", &reg, &value) != 2) {
            fputs("Invalid OV9281 mode table\n", stderr);
            result = -1;
            break;
        }
        result = sensor_write(camera->i2c, reg, value);
    }
    if (ferror(mode))
        result = -1;
    fclose(mode);
    if (!result && camera->width == CAMERA_SMALL_WIDTH)
        result = sensor_select_small_mode(camera->i2c);
    return result;
}

static int mipi_ioctl(int fd, unsigned long request, void *arg, const char *operation)
{
    if (ioctl(fd, request, arg) == 0)
        return 0;
    perror(operation);
    return -1;
}

#define MIPI(camera, request, arg) mipi_ioctl((camera)->mipi, request, arg, #request)

static int mipi_start(struct camera *camera)
{
    lane_divide_mode_t mode = LANE_DIVIDE_MODE_1;
    combo_dev_t port = 0;
    combo_dev_attr_t attr = {
        .devno = 0,
        .input_mode = INPUT_MODE_MIPI,
        .data_rate = MIPI_DATA_RATE_X1,
        .img_rect = {0, 0, camera->width, camera->height},
        .mipi_attr = {DATA_TYPE_RAW_10BIT, OT_MIPI_WDR_MODE_NONE, {0, 2, -1, -1}},
    };
    camera->mipi = open("/dev/ot_mipi_rx", O_RDWR | O_CLOEXEC);
    if (camera->mipi < 0) {
        perror("/dev/ot_mipi_rx");
        return -1;
    }
    if (MIPI(camera, OT_MIPI_SET_HS_MODE, &mode))
        return -1;
#ifdef TIDE_CAM_CV610_ISP
    /* Match the OV9281's CSI-2 RAW10 data type on all extended slots. */
    ext_data_type_t ext = {
        .devno = port, .num = 3,
        .ext_data_bit_width = {10, 10, 10},
        .ext_data_type = {0x2b, 0x2b, 0x2b},
    };
    if (camera_pins_open(camera))
        return -1;
#endif
    if (MIPI(camera, OT_MIPI_ENABLE_MIPI_CLOCK, &port))
        return -1;

    camera->mipi_clock = true;
    if (MIPI(camera, OT_MIPI_RESET_MIPI, &port) ||
        MIPI(camera, OT_MIPI_SET_DEV_ATTR, &attr))
        return -1;
#ifdef TIDE_CAM_CV610_ISP
    if (MIPI(camera, OT_MIPI_SET_EXT_DATA_TYPE, &ext))
        return -1;
#endif
    return MIPI(camera, OT_MIPI_UNRESET_MIPI, &port);
}

static void mipi_stop(struct camera *camera)
{
    if (camera->mipi_clock) {
        combo_dev_t port = 0;
        MIPI(camera, OT_MIPI_RESET_MIPI, &port);
        MIPI(camera, OT_MIPI_DISABLE_MIPI_CLOCK, &port);
    }
    if (camera->mipi >= 0)
        close(camera->mipi);
}

#ifdef TIDE_CAM_CV610_ISP
/* Match the SDK quick-start offline route. Nano reads VI channel 0 directly,
 * so only the RAW pipe and uncompressed YUV output need pools. */
static int configure_isp_buffers(const struct camera *camera)
{
    ot_pic_buf_attr pic = {
        .width = camera->width,
        .height = camera->height,
        .align = OT_DEFAULT_ALIGN,
        .bit_width = OT_DATA_BIT_WIDTH_10,
        .pixel_format = OT_PIXEL_FORMAT_RGB_BAYER_10BPP,
        .compress_mode = OT_COMPRESS_MODE_LINE,
        .video_format = OT_VIDEO_FORMAT_LINEAR,
    };
    ot_vb_cfg vb = {.max_pool_cnt = 128};
    vb.common_pool[0].blk_size = ot_common_get_pic_buf_size(&pic);
    vb.common_pool[0].blk_cnt = 4;
    pic.bit_width = OT_DATA_BIT_WIDTH_8;
    pic.pixel_format = OT_PIXEL_FORMAT_YVU_SEMIPLANAR_420;
    pic.compress_mode = OT_COMPRESS_MODE_NONE;
    vb.common_pool[1].blk_size = ot_common_get_pic_buf_size(&pic);
    vb.common_pool[1].blk_cnt = 7;
    const ot_vb_supplement_cfg supplement = {
        .supplement_cfg = OT_VB_SUPPLEMENT_BNR_MOT_MASK | OT_VB_SUPPLEMENT_MOTION_DATA_MASK,
    };
    return MPP(ss_mpi_vb_set_cfg(&vb)) || MPP(ss_mpi_vb_set_supplement_cfg(&supplement));
}
#endif

static int pipe_start(struct camera *camera)
{
#ifndef TIDE_CAM_CV610_ISP
    ot_vb_cfg vb = {
        .max_pool_cnt = 8,
        .common_pool = {{.blk_size = camera->width * camera->height * 2, .blk_cnt = 5}},
    };
#endif
    ot_vi_vpss_mode mode = {{OT_VI_OFFLINE_VPSS_OFFLINE}};
    ot_vi_dev_attr dev = {
        .intf_mode = OT_VI_INTF_MODE_MIPI,
        .work_mode = OT_VI_WORK_MODE_MULTIPLEX_1,
        .component_mask = {0xfff00000, 0},
        .scan_mode = OT_VI_SCAN_PROGRESSIVE,
        .ad_chn_id = {-1, -1, -1, -1},
        .data_seq = OT_VI_DATA_SEQ_YVYU,
        .sync_cfg = {
            .vsync = OT_VI_VSYNC_FIELD,
            .vsync_neg = OT_VI_VSYNC_NEG_HIGH,
            .hsync = OT_VI_HSYNC_VALID_SIG,
            .hsync_neg = OT_VI_HSYNC_NEG_HIGH,
            .vsync_valid = OT_VI_VSYNC_VALID_SIG,
            .vsync_valid_neg = OT_VI_VSYNC_VALID_NEG_HIGH,
        },
        .data_type = OT_VI_DATA_TYPE_RAW,
        .in_size = {camera->width, camera->height},
        .data_rate = OT_DATA_RATE_X1,
    };
    ot_vi_wdr_fusion_grp_attr group = {
        .wdr_mode = OT_WDR_MODE_NONE,
        .cache_line = camera->height,
        .pipe_id = {0},
    };
    ot_vi_pipe_attr pipe = {
#ifdef TIDE_CAM_CV610_ISP
        .pipe_bypass_mode = OT_VI_PIPE_BYPASS_NONE,
        .isp_bypass = TD_FALSE,
        .compress_mode = OT_COMPRESS_MODE_LINE,
#else
        .pipe_bypass_mode = OT_VI_PIPE_BYPASS_BE,
        .isp_bypass = TD_TRUE,
        .compress_mode = OT_COMPRESS_MODE_NONE,
#endif
        .size = {camera->width, camera->height},
        .pixel_format = OT_PIXEL_FORMAT_RGB_BAYER_10BPP,
        .frame_rate_ctrl = {-1, -1},
    };
#ifdef TIDE_CAM_CV610_ISP
    if (configure_isp_buffers(camera))
        return -1;
#else
    if (MPP(ss_mpi_vb_set_cfg(&vb)))
        return -1;
#endif
    if (MPP(ss_mpi_vb_init()))
        return -1;
    camera->pipe_state = VB_READY;
    if (MPP(ss_mpi_sys_init()))
        return -1;
    camera->pipe_state = SYS_READY;
    if (MPP(ss_mpi_sys_set_vi_vpss_mode(&mode)))
        return -1;
#ifdef TIDE_CAM_CV610_ISP
    if (MPP(ss_mpi_sys_set_vi_aiisp_mode(0, OT_VI_AIISP_MODE_DEFAULT)) || mipi_start(camera))
        return -1;
#endif
    if (MPP(ss_mpi_vi_set_dev_attr(0, &dev)) || MPP(ss_mpi_vi_enable_dev(0)))
        return -1;
    camera->pipe_state = DEV_READY;
    if (MPP(ss_mpi_vi_bind(0, 0)))
        return -1;
    camera->pipe_state = BOUND;
    if (MPP(ss_mpi_vi_set_wdr_fusion_grp_attr(0, &group)) ||
        MPP(ss_mpi_vi_create_pipe(0, &pipe)))
        return -1;
    camera->pipe_state = PIPE_CREATED;
#ifndef TIDE_CAM_CV610_ISP
    /* Publish RAW frames at capture end, including the last frame of a burst. */
    const ot_frame_interrupt_attr interrupt = {
        .interrupt_type = OT_FRAME_INTERRUPT_EARLY_END,
        .early_line = camera->height - 100,
    };
    if (MPP(ss_mpi_vi_set_pipe_frame_interrupt_attr(0, &interrupt)))
        return -1;
#endif
    if (MPP(ss_mpi_vi_start_pipe(0)))
        return -1;
    camera->pipe_state = PIPE_RUNNING;
#ifdef TIDE_CAM_CV610_ISP
    return 0;
#else
    const ot_vi_frame_dump_attr dump = {.enable = TD_TRUE, .depth = 2};
    return MPP(ss_mpi_vi_set_pipe_frame_dump_attr(0, &dump));
#endif
}

#ifdef TIDE_CAM_CV610_ISP
int camera_isp_start_sensor(struct camera *camera, uint32_t max_exposure_us, bool external_trigger)
{
    if (sensor_prepare(camera) || sensor_limit_exposure(camera->i2c, max_exposure_us))
        return -1;
    if (external_trigger ? sensor_arm_fsin(camera->i2c) : sensor_write(camera->i2c, 0x0100, 1))
        return -1;
    camera->streaming = true;
    return 0;
}
#endif

struct camera *camera_open_with_options(const struct camera_options *options)
{
    unsigned width = options && options->width ? options->width : CAMERA_WIDTH;
    unsigned height = options && options->height ? options->height : CAMERA_HEIGHT;
    if ((width != CAMERA_WIDTH || height != CAMERA_HEIGHT) &&
        (width != CAMERA_SMALL_WIDTH || height != CAMERA_SMALL_HEIGHT)) {
        fputs("Unsupported OV9281 capture resolution\n", stderr);
        return NULL;
    }
    if (!in_nano_board()) {
        fputs("TideSense Nano hardware is required\n", stderr);
        return NULL;
    }
    struct camera *camera = calloc(1, sizeof(*camera));
    if (!camera)
        return NULL;
    camera->i2c = -1;
    camera->mipi = -1;
    camera->pins = MAP_FAILED;
    camera->clock_page = MAP_FAILED;
    camera->inverted = options && options->inverted;
    camera->width = width;
    camera->height = height;

    bool external_trigger = options && options->external_trigger;
    uint32_t max_exposure_us = options ? options->exposure_max_us : 0;
#ifdef TIDE_CAM_CV610_ISP
    if (!max_exposure_us)
        max_exposure_us = CAMERA_ISP_DEFAULT_EXPOSURE_US;
#endif
    if (check_sdk_idle() || load_mpp() || release_sensor_driver(camera))
        goto fail;
#ifdef TIDE_CAM_CV610_ISP
    if (start_sdk(camera) || pipe_start(camera))
        goto fail;
    camera->isp = camera_isp_open(camera, width, height, max_exposure_us, external_trigger);
    if (!camera->isp)
        goto fail;
#else
    if (camera_pins_open(camera) || sensor_prepare(camera) ||
        (max_exposure_us && sensor_limit_exposure(camera->i2c, max_exposure_us)) ||
        start_sdk(camera) || pipe_start(camera) || mipi_start(camera))
        goto fail;
    if (external_trigger ? sensor_arm_fsin(camera->i2c) : sensor_write(camera->i2c, 0x0100, 1))
        goto fail;
    camera->streaming = true;
#endif
    return camera;

fail:
    camera_close(camera);
    return NULL;
}

struct camera *camera_open(void)
{
    return camera_open_with_options(NULL);
}

static int copy_mono8(const struct camera *camera, const ot_video_frame *frame, uint8_t *pixels)
{
#ifdef TIDE_CAM_CV610_ISP
    return camera_isp_copy_luma(frame, camera->width, camera->height, camera->inverted, pixels);
#else
    const unsigned width = camera->width, height = camera->height;
    const bool inverted = camera->inverted;
    const unsigned stride = frame->stride[0];
    if (frame->width != width || frame->height != height ||
        frame->pixel_format != OT_PIXEL_FORMAT_RGB_BAYER_10BPP ||
        stride < width * 10 / 8 || stride > width * 2 ||
        frame->compress_mode != OT_COMPRESS_MODE_NONE) {
        fputs("Unexpected MPP RAW10 frame format\n", stderr);
        return -1;
    }
    const unsigned size = stride * height;
    uint8_t *mapped = ss_mpi_sys_mmap_cached(frame->phys_addr[0], size);
    if (!mapped) {
        fputs("Cannot map MPP frame\n", stderr);
        return -1;
    }
    /* VI DMA owns the buffer until get_pipe_frame returns. Invalidate CPU
     * cache lines before reading it because the physical buffer is recycled. */
    if (MPP(ss_mpi_sys_flush_cache(frame->phys_addr[0], mapped, size))) {
        MPP(ss_mpi_sys_munmap(mapped, size));
        return -1;
    }

    /* The VI dump packs four little-endian 10-bit samples into five bytes. */
    for (unsigned y = 0; y < height; ++y) {
        const uint8_t *raw = mapped + y * stride;
        uint8_t *row = pixels + (inverted ? height - 1 - y : y) * width;
        for (unsigned x = 0; x < width; x += 4, raw += 5) {
            uint8_t *group = row + (inverted ? width - x - 4 : x);
            group[inverted ? 3 : 0] = (raw[0] >> 2) | (raw[1] << 6);
            group[inverted ? 2 : 1] = (raw[1] >> 4) | (raw[2] << 4);
            group[inverted ? 1 : 2] = (raw[2] >> 6) | (raw[3] << 2);
            group[inverted ? 0 : 3] = raw[4];
        }
    }
    return MPP(ss_mpi_sys_munmap(mapped, size));
#endif
}

static uint64_t timespec_ns(const struct timespec *time)
{
    return (uint64_t)time->tv_sec * 1000000000 + time->tv_nsec;
}

static int frame_timestamp(struct camera *camera, uint64_t pts, uint64_t *timestamp_ns)
{
    if (!camera->monotonic_anchor_ns) {
        struct timespec before, after;
        td_u64 anchor;
        if (clock_gettime(CLOCK_MONOTONIC, &before) ||
            MPP(ss_mpi_sys_get_cur_pts(&anchor)) ||
            clock_gettime(CLOCK_MONOTONIC, &after))
            return -1;
        /* Match the driver's microsecond PTS clock to userspace CLOCK_MONOTONIC. */
        uint64_t first = timespec_ns(&before);
        camera->pts_anchor_us = anchor;
        camera->monotonic_anchor_ns = first + (timespec_ns(&after) - first) / 2;
    }
    const uint64_t anchor_ns = camera->monotonic_anchor_ns;
    if (!pts)
        return -1;
    if (pts >= camera->pts_anchor_us) {
        uint64_t delta = pts - camera->pts_anchor_us;
        if (delta > (UINT64_MAX - anchor_ns) / 1000)
            return -1;
        *timestamp_ns = anchor_ns + delta * 1000;
    } else {
        uint64_t delta = camera->pts_anchor_us - pts;
        if (delta > anchor_ns / 1000)
            return -1;
        *timestamp_ns = anchor_ns - delta * 1000;
    }
    return 0;
}

int camera_read_frame(struct camera *camera, uint8_t *pixels,
                      struct camera_frame *info)
{
    ot_video_frame_info frame = {0};
#ifdef TIDE_CAM_CV610_ISP
    td_s32 code = ss_mpi_vi_get_chn_frame(0, 0, &frame, 250);
#else
    td_s32 code = ss_mpi_vi_get_pipe_frame(0, &frame, 250);
#endif
    if (code == OT_ERR_VI_BUF_EMPTY || code == OT_ERR_VI_TIMEOUT)
        return CAMERA_FRAME_TIMEOUT;
    if (code != TD_SUCCESS)
        return check_mpp("get VI frame", code);
    int result = 0;
    if (info) {
        result = frame_timestamp(camera, frame.video_frame.pts, &info->timestamp_ns);
        if (result)
            fputs("Cannot convert CV610 VI frame timestamp\n", stderr);
        info->time_ref = frame.video_frame.time_ref;
    }
    if (!result)
        result = copy_mono8(camera, &frame.video_frame, pixels);
#ifdef TIDE_CAM_CV610_ISP
    if (MPP(ss_mpi_vi_release_chn_frame(0, 0, &frame)))
#else
    if (MPP(ss_mpi_vi_release_pipe_frame(0, &frame)))
#endif
        result = CAMERA_FRAME_ERROR;
    return result;
}

int camera_read(struct camera *camera, uint8_t *pixels)
{
    return camera_read_frame(camera, pixels, NULL) == CAMERA_FRAME_OK ? 0 : -1;
}

int camera_stop(struct camera *camera)
{
    if (!camera || !camera->streaming)
        return 0;
    if (sensor_write(camera->i2c, 0x0100, 0))
        return -1;
    camera->streaming = false;
    return 0;
}

void camera_close(struct camera *camera)
{
    if (!camera)
        return;

#ifdef TIDE_CAM_CV610_ISP
    camera_isp_close(camera->isp);
#endif
    if (camera->i2c >= 0) {
        if (camera->sensor_detected)
            sensor_write(camera->i2c, 0x0100, 0);
        close(camera->i2c);
    }
#ifndef TIDE_CAM_CV610_ISP
    mipi_stop(camera);
#endif
    if (camera->pipe_state >= PIPE_RUNNING)
        MPP(ss_mpi_vi_stop_pipe(0));
    if (camera->pipe_state >= PIPE_CREATED)
        MPP(ss_mpi_vi_destroy_pipe(0));
    if (camera->pipe_state >= BOUND)
        MPP(ss_mpi_vi_unbind(0, 0));
    if (camera->pipe_state >= DEV_READY)
        MPP(ss_mpi_vi_disable_dev(0));
#ifdef TIDE_CAM_CV610_ISP
    mipi_stop(camera);
#endif
    if (camera->pipe_state >= SYS_READY)
        MPP(ss_mpi_sys_exit());
    if (camera->pipe_state >= VB_READY)
        MPP(ss_mpi_vb_exit());
    if (camera->sdk_server) {
        /* Stop the local heartbeat and close its pooled sockets before the
         * server tears down the backing client and virtual FD lists. */
        osal_uds_client_exit();
        osal_uds_server_stop();
    }
#ifdef TIDE_CAM_CV610_IVE
    if (camera->ive_started)
        ot_ive_mod_exit();
#endif
    while (camera->module_count)
        sdk_modules[--camera->module_count].exit();

    camera_pins_close(camera);
    if (camera->restore_binding)
        sensor_binding(SENSOR_DRIVER "/bind");
    free(camera);
}
