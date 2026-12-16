/* Exercise the actual output loop with the SDK's nonstandard success returns. */
#include "tidesense.h"
#include <assert.h>
#include <errno.h>
#include <linux/usb/g_uvc.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

volatile sig_atomic_t ts_stopped;
static unsigned dequeued, queued, mapped, unmapped, failed_queue;
static struct ts_source *test_source;
static unsigned char *buffers[3];
int __wrap_open(const char *path, int flags, ...) {
 (void)flags; assert(!strcmp(path, "/mock/video0")); return 100;
}
int __wrap_close(int fd) { assert(fd == 100); return 0; }
void *__wrap_mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset) {
 (void)addr; (void)prot; (void)flags; (void)offset; assert(fd == 100);
 void *p = malloc(length); assert(p && mapped < 3); buffers[mapped++] = p; return p;
}
int __wrap_munmap(void *addr, size_t length) { (void)length; free(addr); ++unmapped; return 0; }
int __wrap_poll(struct pollfd *fds, nfds_t n, int timeout) {
 (void)timeout; assert(n == 1 && fds[0].fd == 100); fds[0].revents = POLLPRI; return 1;
}
int __wrap_ioctl(int fd, unsigned long request, ...) {
 assert(fd == 100); va_list ap; va_start(ap, request); void *arg = va_arg(ap, void *); va_end(ap);
 switch (request) {
 case VIDIOC_QUERYCAP: strcpy((char *)((struct v4l2_capability *)arg)->driver, "g_uvc"); return 0;
 case VIDIOC_SUBSCRIBE_EVENT: case VIDIOC_S_FMT: return 0;
 case VIDIOC_REQBUFS: ((struct v4l2_requestbuffers *)arg)->count = 3; return 3;
 case VIDIOC_QUERYBUF: ((struct v4l2_buffer *)arg)->length = TS_FRAME_MAX; return 0;
 case VIDIOC_DQEVENT:
  if (!dequeued++) { ((struct v4l2_event *)arg)->type = UVC_EVENT_STREAMON; return 0; }
  if (failed_queue == 1) {
   assert(test_source->imu.count == (test_source->events ? 2u : 1u)); /* Failed QBUF must not consume IMU. */
   failed_queue = 2;
   ((struct v4l2_event *)arg)->type = UVC_EVENT_STREAMON; return 0;
  }
  errno = ENOENT; return -1;
 case VIDIOC_STREAMON: case VIDIOC_STREAMOFF: return 0;
 case VIDIOC_DQBUF: errno = EAGAIN; return -1;
 case VIDIOC_QBUF:
  if (test_source->events) {
   unsigned index = ((struct v4l2_buffer *)arg)->index;
   assert(index < 3);
   const unsigned char *metadata = buffers[index] + 6;
   assert(!memcmp(metadata, "TIDESNS", 7));
   assert(metadata[14] & TS_FLAG_EVENT_IMAGE);
   assert(metadata[48] == 210 && metadata[56] == 1);
   assert(test_source->imu.count == 2);
  }
  assert(((struct v4l2_buffer *)arg)->bytesused > TS_META_HEADER);
  if (!failed_queue) { failed_queue = 1; errno = ENODEV; return -1; }
  ++queued; ts_stopped = 1; return 1;
 default: assert(!"unexpected ioctl"); return -1;
 }
}
int main(void) {
 struct ts_source *source = calloc(1, sizeof(*source)); assert(source);
 test_source = source;
 pthread_mutex_init(&source->lock, NULL); pthread_mutex_init(&source->imu.lock, NULL);
 source->latest.seq = 1; source->latest.left_ns = source->latest.right_ns = 1000000000;
 memcpy(source->latest.jpeg, "\xff\xd8\xff\xd9", 4); source->latest.size = 4;
 source->imu.count = 1; source->imu.ring[0].seq = 1; source->imu.ring[0].ns = 1000000000;
 source->imu.accel_scale = .004788403; source->imu.gyro_scale = .001065264;
 assert(!ts_uvc_run(source, "/mock/video0", NULL, 3072));
 assert(queued == 1 && mapped == 3 && unmapped == 3 && source->imu.count == 0);
 ts_stopped = 0;
 dequeued = queued = mapped = unmapped = failed_queue = 0;
 source->events = 1;
 source->mode = ts_mode_find("events210");
 assert(source->mode && source->mode->fps == 210 && source->mode->usb_interval == 1);
 source->latest.fps = 210;
 source->latest.fsin_ns = source->latest.left_ns;
 source->latest.exposure_ns = 491400;
 source->history = calloc(TS_HISTORY, sizeof(*source->history)); assert(source->history);
 for (unsigned i = 0; i < TS_HISTORY; ++i) source->history[i] = source->latest;
 source->history[0].seq = 9;
 source->history[1].seq = 6;
 source->history[2].seq = 8;
 assert(ts_next_frame(source, 0)->seq == 9);
 assert(ts_next_frame(source, 5)->seq == 6);
 assert(ts_next_frame(source, 6)->seq == 8);
 assert(ts_next_frame(source, 8)->seq == 9);
 source->imu.count = 2;
 source->imu.ring[source->imu.head].seq = 2;
 source->imu.ring[source->imu.head + 1].seq = 3;
 source->imu.ring[source->imu.head + 1].ns = source->latest.fsin_ns;
 source->imu.ring[source->imu.head].ns = 1;
 assert(!ts_uvc_run(source, "/mock/video0", NULL, 1024));
 assert(queued == 1 && mapped == 3 && unmapped == 3 && source->imu.count == 0);
 free(source->history);
 pthread_mutex_destroy(&source->imu.lock); pthread_mutex_destroy(&source->lock); free(source);
 puts("REQBUFS=3, QBUF=1 and empty-event ENOENT accepted; IMU committed exactly once");
 return 0;
}
