#pragma once
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

// A sparse grid votes on inter-frame brightness ratio. Ignore black and
// saturated samples and require a coherent majority before changing reference.
struct ExposureGrid {
 uint8_t old[400];
};
static inline unsigned exposure_ratio(struct ExposureGrid *g, const uint8_t *src, unsigned stride,
                                      int reset) {
 unsigned hist[97] = {0}, n = 0, index = 0;
 for (unsigned y = 10; y < 400; y += 20)
  for (unsigned x = 16; x < 640; x += 32) {
   unsigned a = g->old[index], b = src[y * stride + x];
   g->old[index++] = b;
   if (reset || a < 24 || b < 16 || a > 230 || b > 240)
    continue;
   unsigned bin = (b * 32 + a / 2) / a;
   if (bin >= 8 && bin <= 96) {
    ++hist[bin];
    ++n;
   }
  }
 if (n < 64)
  return 256;
 unsigned median = 8, sum = 0;
 for (; median <= 96; median++)
  if ((sum += hist[median]) * 2 >= n)
   break;
 if (median >= 30 && median <= 34)
  return 256;
 unsigned agree = 0;
 for (unsigned j = median - 2; j <= median + 2 && j <= 96; j++)
  agree += hist[j];
 return agree * 5 >= n * 3 ? median * 8 : 256;
}
static inline void adjust_reference(uint8_t *ref, unsigned ratio) {
 if (ratio == 256)
  return;
 // ratio/8 is Q5, bounded to 96. Multiply before saturating to eight bits.
#ifdef __ARM_NEON
 for (int x = 0; x < 640; x += 16) {
  uint8x16_t a = vld1q_u8(ref + x);
  uint8x8_t scale = vdup_n_u8((uint8_t)(ratio / 8));
  uint8x8_t lo = vqrshrn_n_u16(vmull_u8(vget_low_u8(a), scale), 5);
  uint8x8_t hi = vqrshrn_n_u16(vmull_u8(vget_high_u8(a), scale), 5);
  vst1q_u8(ref + x, vcombine_u8(lo, hi));
 }
#else
 for (unsigned x = 0; x < 640; x++) {
  unsigned scaled = (ref[x] * ratio + 128) >> 8;
  ref[x] = (uint8_t)(scaled > 255 ? 255 : scaled);
 }
#endif
}

static inline void ts_event_row(uint8_t *dst, const uint8_t *src, uint8_t *ref, unsigned width,
                                int reset) {
 // Approximate log contrast
 // with (reference + 16)/4 up and (reference + 16)* 3/16 down.
 unsigned x = 0;
#ifdef __ARM_NEON
 for (; x + 16 <= width; x += 16) {
  uint8x16_t v = vld1q_u8(src + x);
  uint8x16_t r = reset ? v : vld1q_u8(ref + x);
  uint8x16_t up = vaddq_u8(vshrq_n_u8(r, 2), vdupq_n_u8(4));
  uint8x16_t down = vsubq_u8(up, vshrq_n_u8(up, 2));
  uint8x16_t on = vcgeq_u8(vqsubq_u8(v, r), up);
  uint8x16_t off = vcgeq_u8(vqsubq_u8(r, v), down);
  vst1q_u8(ref + x, vbslq_u8(vorrq_u8(on, off), v, r));
  vst1q_u8(dst + x, vbslq_u8(on, vdupq_n_u8(235), vbslq_u8(off, vdupq_n_u8(16), vdupq_n_u8(128))));
 }
#endif
 for (; x < width; x++) {
  unsigned v = src[x], r = reset ? v : ref[x], up = (r >> 2) + 4, down = up - (up >> 2);
  int on = v >= r + up, off = r >= v + down;
  dst[x] = on ? 235 : off ? 16 : 128;
  ref[x] = (uint8_t)((on || off) ? v : r);
 }
}

static inline void ts_reverse_row(uint8_t *row, unsigned width) {
 unsigned i = 0;
#ifdef __ARM_NEON
 for (; i + 16 <= width / 2; i += 16) {
  uint8x16_t a = vrev64q_u8(vld1q_u8(row + i));
  uint8x16_t b = vrev64q_u8(vld1q_u8(row + width - i - 16));
  vst1q_u8(row + i, vextq_u8(b, b, 8));
  vst1q_u8(row + width - i - 16, vextq_u8(a, a, 8));
 }
#endif
 for (; i < width / 2; i++) {
  uint8_t tmp = row[i];
  row[i] = row[width - 1 - i];
  row[width - 1 - i] = tmp;
 }
}

/* Remove a singleton only when all eight neighbors in this eye are neutral.
 * A deleted pixel cannot have supported another event, so in-place is safe.
 * Keep the border where a complete neighborhood is unavailable. */
static inline void ts_event_filter(uint8_t *image, unsigned stride, unsigned width, unsigned height) {
 for (unsigned y = 1; y + 1 < height; y++) {
  uint8_t *m = image + (size_t)y * stride;
  const uint8_t *a = m - stride, *b = m + stride;
  unsigned x = 1;
#ifdef __ARM_NEON
  const uint8x16_t gray = vdupq_n_u8(128);
  for (; x + 16 < width; x += 16) {
   uint8x16_t n = veorq_u8(vld1q_u8(a + x - 1), gray);
   n = vorrq_u8(n, veorq_u8(vld1q_u8(a + x), gray));
   n = vorrq_u8(n, veorq_u8(vld1q_u8(a + x + 1), gray));
   n = vorrq_u8(n, veorq_u8(vld1q_u8(m + x - 1), gray));
   n = vorrq_u8(n, veorq_u8(vld1q_u8(m + x + 1), gray));
   n = vorrq_u8(n, veorq_u8(vld1q_u8(b + x - 1), gray));
   n = vorrq_u8(n, veorq_u8(vld1q_u8(b + x), gray));
   n = vorrq_u8(n, veorq_u8(vld1q_u8(b + x + 1), gray));
   vst1q_u8(m + x, vbslq_u8(vceqzq_u8(n), gray, vld1q_u8(m + x)));
  }
#endif
  for (; x + 1 < width; x++)
   if (m[x] != 128 && a[x - 1] == 128 && a[x] == 128 && a[x + 1] == 128 && m[x - 1] == 128 &&
       m[x + 1] == 128 && b[x - 1] == 128 && b[x] == 128 && b[x + 1] == 128)
    m[x] = 128;
 }
}

/* Single-pass RAW8 contrast detector. Keep references in sensor order.
 * The noise floor protects dark pixels; fold left rotation into the store. */
static inline void ts_fast210(uint8_t *dst, unsigned pitch, const uint8_t *src, unsigned stride,
                              uint8_t *ref, unsigned ratio, int reset, int rotate) {
 for (unsigned y = 0; y < 400; ++y) {
  uint8_t *out = dst + (rotate ? 399 - y : y) * pitch;
  const uint8_t *in = src + stride * y;
  uint8_t *r = ref + 640 * y;
  if (reset) {
   memcpy(r, in, 640);
   memset(out, 128, 640);
   continue;
  }
  if (ratio != 256) adjust_reference(r, ratio);
#ifdef __ARM_NEON
  for (unsigned x = 0; x < 640; x += 16) {
   uint8x16_t v = vld1q_u8(in + x), old = vld1q_u8(r + x);
   uint8x16_t threshold = vsraq_n_u8(vdupq_n_u8(7), old, 2);
   uint8x16_t changed = vcgeq_u8(vabdq_u8(v, old), threshold);
   uint8x16_t sign = vbslq_u8(vcgtq_u8(v,old), vdupq_n_u8(235), vdupq_n_u8(16));
   uint8x16_t pixels = vbslq_u8(changed, sign, vdupq_n_u8(128));
   vst1q_u8(r+x, vbslq_u8(changed, v, old));
   if (rotate) {
    pixels = vrev64q_u8(pixels);
    vst1q_u8(out+624-x, vextq_u8(pixels,pixels,8));
   } else vst1q_u8(out+x,pixels);
  }
#else
  for (unsigned x = 0; x < 640; ++x) {
   int d = in[x] - r[x], t = 7 + (r[x] >> 2);
   out[rotate ? 639-x : x] = d >= t ? 235 : d <= -t ? 16 : 128;
   if (d >= t || d <= -t) r[x] = in[x];
  }
#endif
 }
}
