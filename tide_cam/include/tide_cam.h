#ifndef TIDE_CAM_H
#define TIDE_CAM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TIDE_CAM_MAX_CAMERAS 4u
#define TIDE_CAM_DEFAULT_EXPOSURE_MAX_US 500u
#define TIDE_CAM_MASTER_UNSPECIFIED UINT32_MAX

typedef struct tide_cam tide_cam;

typedef enum {
    TIDE_CAM_OK = 0,
    TIDE_CAM_INVALID = -1,
    TIDE_CAM_UNSUPPORTED = -2,
    TIDE_CAM_BUSY = -3,
    TIDE_CAM_IO = -4,
    TIDE_CAM_NO_MEMORY = -5,
    TIDE_CAM_TIMEOUT = -6,
    TIDE_CAM_STOPPED = -7,
    TIDE_CAM_OVERFLOW = -8,
    TIDE_CAM_DISCONTINUITY = -9,
    TIDE_CAM_NOT_FOUND = -10
} tide_cam_status;

typedef enum { TIDE_CAM_MONO8 = 1 } tide_cam_pixel_format;
typedef enum {
    TIDE_CAM_SYNC_NONE = 0,
    TIDE_CAM_SYNC_HARDWARE = 1, /* External IMU-triggered FSIN. */
    TIDE_CAM_SYNC_SENSOR_MASTER = 2
} tide_cam_sync;
typedef enum {
    TIDE_CAM_LATEST = 0,
    TIDE_CAM_FIFO = 1,
    TIDE_CAM_FIFO_DROP_OLDEST = 2 /* Accept input gaps and evict oldest queued frame on overflow. */
} tide_cam_queue;
typedef enum { TIDE_CAM_CLOCK_MONOTONIC = 1 } tide_cam_clock;
typedef enum {
    TIDE_CAM_TIMESTAMP_VI_ARRIVAL = 1,
    TIDE_CAM_TIMESTAMP_VI_SOF = 2 /* Kernel CLOCK_MONOTONIC sampled in the VI SOF interrupt; not a hardware latch. */
} tide_cam_timestamp_kind;

typedef struct {
    uint32_t width, height;
    tide_cam_pixel_format pixel_format;
} tide_cam_mode;

typedef struct {
    uint32_t num, den;
} tide_cam_rate;

typedef struct {
    uint32_t camera_count;
    uint32_t mode_count;
    const tide_cam_mode *modes; /* Static storage, valid for process lifetime. */
    uint32_t sync_modes;       /* Bit (1u << tide_cam_sync). */
    tide_cam_clock clock;
    tide_cam_timestamp_kind timestamp_kind;
    tide_cam_rate hardware_sync_fps; /* Read-only trigger cadence, never a setting. */
    tide_cam_rate free_run_fps_min, free_run_fps_max, free_run_fps_default;
} tide_cam_caps;

typedef struct {
    uint32_t struct_size; /* Set by tide_cam_config_init. Append future fields. */
    tide_cam_mode mode;
    tide_cam_rate fps;    /* Requested rate. Use {0,0} for external IMU-triggered FSIN. */
    tide_cam_sync sync;
    /* Stable board ID in SENSOR_MASTER mode, MASTER_UNSPECIFIED otherwise. */
    uint32_t master_camera_id;
    tide_cam_queue queue;
    uint32_t buffer_count; /* 3..64 frame sets, including outstanding leases. */
    uint32_t exposure_max_us;
    uint32_t jpeg_quality; /* 0=disabled (default), 1..99=direct VI JPEG encoding. */
    /* Preview only: deliver available cameras independently. Default 0 requires
     * a complete set of cameras on stereo boards. Incompatible with direct VI JPEG encoding. */
    uint32_t allow_partial;
    uint32_t inverted_cameras; /* Bit (1u << camera_id) selects 180° rotation. Default 0. */
} tide_cam_config;

typedef struct {
    const uint8_t *data; /* One complete, contiguous JPEG. Read-only until release. */
    uint32_t size;
    uint32_t camera_id;
    uint32_t width, height;
    uint64_t timestamp_ns; /* Original monotonic VI arrival time, as for mono8. */
} tide_cam_jpeg_frame;

typedef struct {
    uint64_t sequence; /* Same source pair number as the mono8 stream. */
    tide_cam_jpeg_frame frames[2]; /* 0=left, 1=right; same orientation as mono8. */
} tide_cam_jpeg_pair;

typedef struct {
    uint32_t camera_id; /* Stable board order: TideSense 0=left, 1=right. */
    uint32_t width, height, stride;
    tide_cam_pixel_format pixel_format;
    const uint8_t *data;
    uint64_t data_size;
    uint64_t timestamp_ns; /* VI PTS in CLOCK_MONOTONIC. See timestamp_kind. */
    uint32_t sensor_sequence; /* One count per source frame, wraps as uint32_t. */
} tide_cam_frame;

typedef struct {
    uint64_t sequence; /* One count per frame set accepted from the backend, before queueing. */
    uint64_t timestamp_ns; /* First available camera's VI timestamp. */
    uint32_t camera_count; /* Delivered frames; use camera_id to identify each. */
    tide_cam_sync sync; /* Configured synchronization, not an accuracy claim. */
    tide_cam_clock clock;
    tide_cam_timestamp_kind timestamp_kind;
    tide_cam_frame frames[TIDE_CAM_MAX_CAMERAS];
    /* Only populated in SENSOR_MASTER mode. FSIN is the observed edge in
     * CLOCK_MONOTONIC. Sequence gaps may be estimated after lost/delayed IIO
     * events, and do not prove the exact number of electrical pulses. Exposure
     * duration does not locate the exposure midpoint. */
    uint64_t fsin_sequence, fsin_timestamp_ns, exposure_ns;
} tide_cam_frame_set;

typedef struct {
    uint64_t captured, acquired, replaced;
    uint32_t queued, leased;
    int terminal_status;
} tide_cam_stats;

/* Pass sizeof(*config). Unknown config sizes return UNSUPPORTED and leave it intact. */
int tide_cam_config_init(tide_cam_config *config, size_t size);
/* Explicitly apply device settings from a key=value file. A missing file returns
 * NOT_FOUND and leaves config unchanged; malformed files return INVALID. */
int tide_cam_config_load_file(const char *path, tide_cam_config *config,
                              char *error, uint32_t error_size);
/* Selects free-running capture and the backend's default free-run frame rate. */
int tide_cam_config_init_free_run(tide_cam_config *config, size_t size);
int tide_cam_query_caps(tide_cam_caps *caps);
/* Error text is optional, copied to error_size bytes including NUL. */
int tide_cam_open(const tide_cam_config *config, tide_cam **camera,
                  char *error, uint32_t error_size);
/* timeout_ms: -1=infinite, 0=poll. A successful acquire must be released once.
 * Frame pointers/pixels remain valid until release, including after stop.
 * This is one stream with one logical consumer; outstanding leases are allowed.
 * Pending frames drain before a terminal error/STOPPED is returned. */
int tide_cam_acquire(tide_cam *camera, const tide_cam_frame_set **frames, int timeout_ms);
int tide_cam_release(tide_cam *camera, const tide_cam_frame_set *frames);
/* Waits for the next pair and encodes it in the CALLING thread. No rate limit,
 * encoding worker, JPEG copy or dropping queue. jpeg_quality must be nonzero.
 * One logical JPEG consumer; one outstanding pair, released exactly once.
 * Until release, capture applies backpressure (including to the mono8 stream).
 * Calls waiting for a pair wake on stop/failure. A concurrent get while encoding
 * or while a pair is borrowed returns BUSY. Stop preserves borrowed JPEG bytes. */
int tide_cam_get_jpeg(tide_cam *camera, const tide_cam_jpeg_pair **pair);
int tide_cam_release_jpeg(tide_cam *camera, const tide_cam_jpeg_pair *pair);
/* Stops/joins capture; wakes blocked acquire/get_jpeg calls. With JPEG enabled
 * borrowed bytes stay valid. Sensor-master and JPEG sessions retain the SDK
 * system and camera reservation until close. Release any caller-owned SDK
 * encoder and buffers before close. stop/close must be externally serialized;
 * neither is signal-handler safe. */
int tide_cam_stop(tide_cam *camera);
/* Returns BUSY without stopping/freeing while mono8/JPEG is leased or encoding.
 * No other API call may run concurrently with close. NULL is accepted. */
int tide_cam_close(tide_cam *camera);
int tide_cam_get_stats(tide_cam *camera, tide_cam_stats *stats);
int tide_cam_get_error(tide_cam *camera, char *error, uint32_t error_size);
const char *tide_cam_status_string(int status);

#ifdef __cplusplus
}
#endif
#endif
