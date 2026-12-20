/* TideSense UVC. Wire integers are explicitly little-endian. */
#ifndef TIDESENSE_UVC_H
#define TIDESENSE_UVC_H
#include <stdint.h>
#include <stddef.h>
#include <pthread.h>
#include <stdatomic.h>
#include <signal.h>

#define TS_FRAME_MAX (512U * 1024U)
#define TS_META_HEADER 96U
#define TS_SYNC_META_HEADER 112U
#define TS_SAMPLE_SIZE 32U
#define TS_BATCH_MAX 1024U
#define TS_RING_SIZE 2048U
#define TS_META_MAX (TS_SYNC_META_HEADER + TS_SAMPLE_SIZE * TS_BATCH_MAX)
#define TS_FLAG_VI_MONOTONIC 1U
#define TS_FLAG_IMU_GAP 2U
#define TS_FLAG_OVERFLOW 4U
#define TS_FLAG_PAIR_DROP 8U
#define TS_FLAG_DISCONTINUITY 16U
#define TS_FLAG_FSIN_MONOTONIC 32U
#define TS_FLAG_EVENT_IMAGE 64U
#define TS_GAIN_ONE_Q10 1024U

struct ts_mode {
 const char *name;
 unsigned width, height, fps, usb_interval, quality;
};

const struct ts_mode *ts_mode_find(const char *);

#define TS_PHASE_TILES 24U
struct ts_phase_sample {
 uint64_t stamp_ns;
 uint16_t luma[TS_PHASE_TILES]; /* Mean gray level times 100. */
 uint16_t clipped[TS_PHASE_TILES]; /* Saturated pixel fraction times 1000. */
};
struct ts_phase_plan {
 uint64_t anchor_ns, light_period_ns, observed_until_ns;
};
void ts_phase_meter(struct ts_phase_sample *, unsigned eye, const uint8_t *, unsigned stride);
int ts_phase_fit_files(const char *survey, const char *registration, const char *output);
int ts_phase_load(const char *, struct ts_phase_plan *, uint64_t max_age_ns, uint64_t now_ns);
int64_t ts_phase_error(const struct ts_phase_plan *, uint64_t edge_ns);
unsigned ts_phase_row_ns(uint64_t elapsed_ns, uint64_t frames, unsigned fps, unsigned lines);
int ts_phase_converged(unsigned *stable, int64_t error_ns);
unsigned ts_phase_frame_lines(unsigned center_lines, unsigned row_ns, int64_t error_ns);

struct ts_sample {
 uint64_t seq, ns;
 int16_t axis[6];
 uint32_t flags;
};
struct ts_frame {
 uint64_t seq, left_ns, right_ns, pair_drops, fsin_ns;
 uint32_t left_ref, right_ref, fps, exposure_ns;
 size_t size;
 uint8_t jpeg[TS_FRAME_MAX];
};
struct ts_imu {
 int fd, enabled, rate_changed, fsin_started;
 char sysfs[512];
 unsigned old_rate;
 double accel_scale, gyro_scale;
 pthread_t thread;
 int thread_started;
 pthread_mutex_t lock;
 struct ts_sample ring[TS_RING_SIZE];
 size_t head, count;
 uint64_t seq, last_ns, drops, gap_events;
 atomic_int quit, error;
};
struct ts_source {
 pthread_mutex_t lock;
 struct ts_frame latest;
 struct ts_frame *history;
 unsigned newest;
 struct ts_imu imu;
 pthread_t thread;
 int thread_started;
 atomic_int quit, error, ready;
 unsigned quality, master_camera_id, exposure_us;
 int sensor_sync;
 struct ts_phase_plan phase;
 const char *ini;
 const char *phase_meter_path;
 const char *phase_ready_path;
 int events, rotate_event_left;
 const struct ts_mode *mode;
};
/* At 210 fps retain two extra frames for short USB scheduling stalls.
 * Caller holds the source lock. Reopens always start at the live edge. */
#define TS_HISTORY 3U
static inline struct ts_frame *ts_next_frame(struct ts_source *src, uint64_t after) {
 if (!src->history) return &src->latest;
 struct ts_frame *next = &src->history[src->newest];
 if (after) {
  for (unsigned i = 0; i < TS_HISTORY; ++i) {
   struct ts_frame *f = &src->history[i];
   if (f->seq > after && f->seq < next->seq) next = f;
  }
 }
 return next;
}
extern volatile sig_atomic_t ts_stopped;
uint64_t ts_now(void);
int ts_setting(const struct ts_imu *, const char *, const char *);
int ts_imu_open(struct ts_imu *);
void ts_imu_close(struct ts_imu *);
/* Peek is transactional: retire samples only after the output was accepted. */
size_t ts_imu_window(struct ts_imu *, uint64_t, uint64_t, struct ts_sample *, size_t, uint64_t *);
void ts_imu_commit(struct ts_imu *, uint64_t);
size_t ts_metadata(uint8_t *, const struct ts_frame *, const struct ts_imu *,
                   const struct ts_sample *, size_t, uint64_t, uint64_t, unsigned);
size_t ts_jpeg_with_metadata(uint8_t *, size_t, const struct ts_frame *, const uint8_t *, size_t);
int ts_source_open(struct ts_source *);
int ts_source_wait_ready(struct ts_source *);
void ts_source_close(struct ts_source *);
int ts_uvc_run(struct ts_source *, const char *, const char *, unsigned);
int ts_file_run(struct ts_source *, const char *, unsigned);
#endif
