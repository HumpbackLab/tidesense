#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "event_preview.h"

static uint8_t frame[400][1280], ref[640], dst[640], src[640];
/* Compare the streaming path to the full-image implementation with padding,
 * both orientations, exposure steps, and simulated discontinuities. */
static void check_fast_path(void) {
 static uint8_t input[400 * 672], fast[400 * 1312], slow[400 * 1312];
 static uint8_t history[2][400 * 640], baseline[2][400 * 640];
 uint32_t state = 123;
 for (unsigned f = 0; f < 12; ++f) {
  memset(fast, 0x55, sizeof fast);
  memset(slow, 0x55, sizeof slow);
  for (unsigned eye = 0; eye < 2; ++eye) {
   int reset = !f || f == 7;
   unsigned ratio = f == 3 ? 384 : f == 5 ? 192 : 256;
   for (unsigned i = 0; i < sizeof input; ++i) {
    state = state * 1664525u + 1013904223u;
    if (reset || f == 2 || state >> 28 == 0)
     input[i] = state >> 24;
   }
   ts_fast210(fast + eye * 640, 1312, input, 672, history[eye], ratio, reset, !eye);
   for (unsigned y = 0; y < 400; ++y) {
    uint8_t *row = slow + (eye ? y : 399 - y) * 1312 + eye * 640;
    uint8_t *r = baseline[eye] + y * 640;
    if (ratio != 256)
     adjust_reference(r, ratio);
    for (unsigned x = 0; x < 640; ++x) {
     int value = input[y * 672 + x], delta = value - r[x];
     int threshold = 7 + r[x] / 4;
     row[x] = reset ? 128 : delta >= threshold ? 235 : delta <= -threshold ? 16 : 128;
     if (reset || row[x] != 128) r[x] = value;
    }
    if (!eye)
     ts_reverse_row(row, 640);
   }
  }
  assert(!memcmp(fast, slow, sizeof fast));
  assert(!memcmp(history, baseline, sizeof history));
 }
 /* A bright bar advances every sample. Neither polarity may linger. */
 memset(input, 40, sizeof input);
 ts_fast210(fast, 1312, input, 672, *history, 256, 1, 0);
 for (unsigned i = 0; i < 210; ++i) {
  unsigned x = 10 + i * 2;
  memset(input + 200 * 672 + x - 2, 40, 2);
  memset(input + 200 * 672 + x, 160, 2);
  ts_fast210(fast, 1312, input, 672, *history, 256, 0, 0);
  assert(fast[200 * 1312 + x] == 235);
  assert(fast[200 * 1312 + x - 2] == (i ? 16 : 128));
  assert(fast[200 * 1312 + x - 4] == 128);
 }
}
static void check_full_rate(void) {
 static uint8_t input[400 * 672], output[400 * 1312], history[400 * 640];
 for (int flip = 0; flip < 2; ++flip) {
  memset(output, 55, sizeof output);
  memset(input, 80, sizeof input);
  ts_fast210(output, 1312, input, 672, history, 256, 1, flip);
  for (unsigned i = 0; i < sizeof input; ++i) input[i] = (uint8_t)(i * 57);
  ts_fast210(output, 1312, input, 672, history, 256, 0, flip);
  for (unsigned y = 0; y < 400; ++y) {
   for (unsigned x = 0; x < 640; ++x) {
    int v = input[y * 672 + x];
    int expected = v >= 107 ? 235 : v <= 53 ? 16 : 128;
    assert(output[(flip ? 399-y : y) * 1312 + (flip ? 639-x : x)] == expected);
    assert(history[y*640+x] == (expected == 128 ? 80 : v));
   }
   for (unsigned x = 640; x < 1312; ++x) assert(output[y*1312+x] == 55);
  }
 }
}
int main(void) {
 check_full_rate();
 check_fast_path();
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
