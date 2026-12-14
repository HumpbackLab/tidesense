#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "event_preview.h"

static uint8_t frame[400][1280], ref[640], dst[640], src[640];
int main(void) {
 struct ExposureGrid g = {0};
 memset(frame, 64, sizeof frame);
 assert(exposure_ratio(&g, *frame, 1280, 1) == 256);
 memset(frame, 96, sizeof frame);
 assert(exposure_ratio(&g, *frame, 1280, 0) == 384);
 memset(ref, 64, 640);
 adjust_reference(ref, 384);
 memset(src, 96, 640);
 ts_event_row(dst, src, ref, 640, 0);
 for (int i = 0; i < 640; i++)
  assert(dst[i] == 128);
 src[0] = 125;
 src[17] = 60;
 src[639] = 150;
 ts_event_row(dst, src, ref, 640, 0);
 assert(dst[0] == 235 && dst[17] == 16 && dst[639] == 235);
 ts_event_row(dst, src, ref, 640, 0);
 for (int i = 0; i < 640; i++)
  assert(dst[i] == 128);
 memset(src, 255, 640);
 ts_event_row(dst, src, ref, 640, 1);
 for (int i = 0; i < 640; i++)
  assert(dst[i] == 128);
 memset(frame, 96, sizeof frame);
 memset(frame, 192, sizeof frame / 4);
 assert(exposure_ratio(&g, *frame, 1280, 0) == 256);
 for (int ratio = 64; ratio <= 768; ratio += 8) {
  for (int i = 0; i < 640; i++)
   ref[i] = (uint8_t)i;
  adjust_reference(ref, ratio);
  for (int i = 0; i < 640; i++) {
   int v = ((uint8_t)i * ratio + 128) / 256;
   assert(ref[i] == (v > 255 ? 255 : v));
  }
 }
 for (unsigned w = 1; w <= 640; w++) {
  for (unsigned i = 0; i < w; i++)
   src[i] = (uint8_t)i;
  ts_reverse_row(src, w);
  for (unsigned i = 0; i < w; i++)
   assert(src[i] == (uint8_t)(w - 1 - i));
 }
 uint8_t left[640] = {0}, right[640] = {0};
 memset(src, 100, sizeof src);
 ts_event_row(dst, src, left, 640, 1);
 ts_event_row(dst, src, right, 640, 1);
 for (unsigned v = 101; v < 129; v++) {
  memset(src, v, 640);
  ts_event_row(dst, src, left, 640, 0);
  assert(dst[0] == 128);
 }
 memset(src, 129, 640);
 ts_event_row(dst, src, left, 640, 0);
 assert(dst[0] == 235 && right[0] == 100);
 memset(frame, 128, sizeof frame);
 frame[3][34] = 235;
 frame[5][16] = 16;
 frame[6][17] = 235;
 frame[4][639] = 235;
 frame[4][640] = 16;
 frame[50][638] = 16;
 ts_event_filter(*frame, 1280, 640, 400);
 assert(frame[3][34] == 128 && frame[50][638] == 128);
 assert(frame[5][16] == 16 && frame[6][17] == 235);
 assert(frame[4][639] == 235 && frame[4][640] == 16);
 puts("event alignment, exposure, contrast, reset and stereo isolation passed");
}
