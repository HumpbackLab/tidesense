#include "tidesense.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

volatile sig_atomic_t ts_stopped;
static void stop(int sig) { (void)sig; ts_stopped = 1; }
static void usage(const char *program) {
 fprintf(stderr, "Usage: %s --ini SENSOR.ini [--device /dev/videoN | --capture OUTPUT.mjpg --frames N] [--mode 400p40|400p50|400p50-ae|events50|events210|800p60|480p180|400p210] [--phase-plan FILE] [--phase-meter FILE] [--master left|right] [--quality 1..99] [--exposure-us N] [--ready-file PATH] [--maxpacket 1024|2048|3072]\n", program);
}
static unsigned interval(const struct ts_mode *mode) {
 return (10000000U + mode->fps / 2) / mode->fps;
}
int main(int argc, char **argv) {
 if (argc == 5 && !strcmp(argv[1], "--fit-phase"))
  return ts_phase_fit_files(argv[2], argv[3], argv[4]) ? 1 : 0;
 if (argc == 3 && !strcmp(argv[1], "--describe")) {
  const struct ts_mode *mode = ts_mode_find(argv[2]);
  if (!mode) { usage(argv[0]); return 2; }
  printf("%u %u %u %u %u\n", mode->width * 2, mode->height, interval(mode),
         mode->usb_interval, TS_FRAME_MAX);
  return 0;
 }
 struct ts_source *src = calloc(1, sizeof(*src));
 if (!src) return 1;
 src->imu.fd = -1;
 src->master_camera_id = 1;
 src->mode = ts_mode_find("400p40");
 const char *device = NULL, *capture = NULL, *ready = NULL, *phase_plan = NULL;
 unsigned frames = 0, maxpacket = 3072;
 int master_selected = 0;
 for (int i = 1; i < argc; ++i) {
  if (i + 1 >= argc) { usage(argv[0]); free(src); return 2; }
  const char *key = argv[i++], *v = argv[i];
  if (!strcmp(key, "--ini")) src->ini = v;
  else if (!strcmp(key, "--mode")) {
   src->events = !strcmp(v, "events50") || !strcmp(v, "events210");
   src->mode = ts_mode_find(v);
  }
  else if (!strcmp(key, "--phase-ready-file")) src->phase_ready_path = v;
  else if (!strcmp(key, "--device")) device = v;
  else if (!strcmp(key, "--capture")) capture = v;
  else if (!strcmp(key, "--phase-plan")) phase_plan = v;
  else if (!strcmp(key, "--phase-meter")) src->phase_meter_path = v;
  else if (!strcmp(key, "--ready-file")) ready = v;
  else if (!strcmp(key, "--master") && (!strcmp(v, "left") || !strcmp(v, "right"))) {
   src->master_camera_id = (unsigned)!strcmp(v, "right");
   master_selected = 1;
  }
  else {
   char *end; unsigned long n = strtoul(v, &end, 10);
   if (!*v || *end || n > 10000000) { usage(argv[0]); free(src); return 2; }
   if (!strcmp(key, "--quality") && n >= 1 && n <= 99) src->quality = n;
   else if (!strcmp(key, "--exposure-us") && n >= 50 && n <= 19000) src->exposure_us = n;
   else if (!strcmp(key, "--frames") && n > 0) frames = n;
   else if (!strcmp(key, "--maxpacket") && (n == 1024 || n == 2048 || n == 3072)) maxpacket = n;
   else { usage(argv[0]); free(src); return 2; }
  }
 }
 struct stat st;
 if (!src->mode || !src->ini || stat(src->ini, &st) || !S_ISREG(st.st_mode) || (!device == !capture) ||
     (capture && !frames) || (device && frames)) {
  usage(argv[0]); free(src); return 2;
 }
 src->sensor_sync = master_selected || src->mode->fps != 40;
 int fast_events = src->events && src->mode->fps == 210;
 if (fast_events && (src->exposure_us > 4500 || src->master_camera_id != 1)) {
  fprintf(stderr, "events210 requires right sync and exposure <= 4500 us.\n");
  free(src); return 2;
 }
 if (fast_events) {
  /* Both sensors become slaves if the backend sees a PWM request, even "0".
     events210 always uses the right sensor as the sync source. */
  if (unsetenv("TIDESENSE_SOC_PWM")) {
   perror("events210 sensor sync"); free(src); return 1;
  }
  if (access("/sys/module/cv181x_vi/parameters/tidesense_rearm_attempts_left", F_OK) ||
      access("/sys/module/cv181x_vi/parameters/tidesense_rearm_attempts_right", F_OK))
   fprintf(stderr, "events210: VI RAW queue recovery not detected. Update the full SG2002 firmware to avoid stalls.\n");
  maxpacket = 1024;
  if (!src->exposure_us) src->exposure_us = 500;
 }
 if (!fast_events && src->exposure_us && strcmp(src->mode->name, "400p50") && !(capture && src->mode->fps > 60)) {
  fprintf(stderr, "--exposure-us requires fixed 400p50, events210 or high-rate file capture.\n");
  free(src); return 2;
 }
 int phase_profile = !strcmp(src->mode->name, "400p50") || !strcmp(src->mode->name, "400p50-ae");
 if (src->phase_ready_path && (!src->events || !phase_plan)) {
  usage(argv[0]); free(src); return 2;
 }
 if (src->phase_meter_path && (src->events || !capture || (src->mode->fps != 210 && src->mode->fps != 50) || phase_plan)) {
  fprintf(stderr, "Phase metering requires a 210 or 50 fps file capture.\n");
  free(src);
  return 2;
 }
 if (phase_plan && (!phase_profile || ts_phase_load(phase_plan, &src->phase, 120000000000ULL, ts_now()))) {
  fprintf(stderr, "Phase lock needs a fresh same-boot plan and a fixed or automatic 400p50 profile.\n");
  free(src);
  return 2;
 }
 setvbuf(stdout, NULL, _IONBF, 0);
 if (!src->quality) src->quality = src->mode->quality;
 struct sigaction sa = {0}; sa.sa_handler = stop;
 sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
 if (fast_events && !capture) {
  src->history = calloc(TS_HISTORY, sizeof(*src->history));
  if (!src->history) { perror("events210 history"); free(src); return 1; }
 }
 int rc = ts_source_open(src);
 if (!rc && src->sensor_sync) rc = ts_source_wait_ready(src);
 if (!rc) rc = capture ? ts_file_run(src, capture, frames) : ts_uvc_run(src, device, ready, maxpacket);
 ts_source_close(src); free(src->history); free(src);
 return rc ? 1 : 0;
}
