// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "shared.h"

// Preserve the A53 runtime's FP32 evaluation order (right product, left FMA).
static inline float us3_mix(float a, float b, float t)
{
    return __builtin_fmaf(1.f - t, a, t * b);
}

// Cache all source column indices and weights once per tensor. Horizontal
// expansion is shared across adjacent output rows (16x in the first stage).
static void us3_interp(const float *input, float *output, int ih, int iw, int oh, int ow)
{
    float rows[2][320], fraction[320];
    uint16_t column[320];
    int tags[2] = {-1,-1};
    const float sx = (float)(iw - 1) / (ow - 1);
    const float sy = (float)(ih - 1) / (oh - 1);
    for (int x = 0; x < ow; ++x) {
        const float u = x * sx;
        column[x] = (int)u;
        fraction[x] = u - column[x];
    }
    for (int y = 0; y < oh; ++y) {
        const float v = y * sy;
        const int lo = (int)v, hi = lo + (lo < ih-1);
        for (int k = lo; k <= hi; ++k) {
            if (tags[k&1] == k) continue;
            const float *p = input + k*iw;
            float *row = rows[k&1];
            for (int x = 0; x < ow; ++x) {
                const int j = column[x];
                row[x] = us3_mix(p[j], p[j+(j < iw-1)], fraction[x]);
            }
            tags[k&1] = k;
        }
        const float t = v - lo;
        const float *top = rows[lo&1], *bottom = rows[hi&1];
        // us3_shape restricts output widths to multiples of eight.
        for (int x = 0; x < ow; x += 8) {
            #pragma GCC unroll 8
            for (int i = x; i < x+8; ++i)
                output[i] = us3_mix(top[i], bottom[i], t);
        }
        output += ow;
    }
}

// Sample four planes at once. Interleaving the same step across channels
// exposes independent FMAs on the C906 without changing the sum order.
static inline void us3_four(const float *restrict p, float *restrict out,
                            int area, int w, float a, float b, float c, float d)
{
    float f0 = p[0]*a, f1 = p[area]*a;
    float f2 = p[2*area]*a, f3 = p[3*area]*a;
    f0 = __builtin_fmaf(p[1], b, f0);
    f1 = __builtin_fmaf(p[area+1], b, f1);
    f2 = __builtin_fmaf(p[2*area+1], b, f2);
    f3 = __builtin_fmaf(p[3*area+1], b, f3);
    p += w;
    f0 = __builtin_fmaf(p[0], c, f0);
    f1 = __builtin_fmaf(p[area], c, f1);
    f2 = __builtin_fmaf(p[2*area], c, f2);
    f3 = __builtin_fmaf(p[3*area], c, f3);
    out[0]      = __builtin_fmaf(p[1], d, f0);
    out[area]   = __builtin_fmaf(p[area+1], d, f1);
    out[2*area] = __builtin_fmaf(p[2*area+1], d, f2);
    out[3*area] = __builtin_fmaf(p[3*area+1], d, f3);
}

// Edges use zero padding. Skip invalid coordinates before any int cast.
static void us3_edge(const float *input, float *output, int channels,
                     int h, int w, float u, float v)
{
    const int area = w*h;
    if (!(u > -1.f && u < w && v > -1.f && v < h)) {
        for (int c = 0; c < channels; ++c) output[c*area] = 0.f;
        return;
    }
    const int x = u < 0.f ? -1 : (int)u;
    const int y = v < 0.f ? -1 : (int)v;
    const float dx = u-x, dy = v-y;
    const float w00 = (1.f-dx)*(1.f-dy), w01 = dx*(1.f-dy);
    const float w10 = (1.f-dx)*dy, w11 = dx*dy;
    const int i = y*w + x;
    for (int c = 0; c < channels; ++c) {
        const float *p = input + c*area;
        float f = 0.f;
        if (y >= 0 && x >= 0) f = p[i]*w00;
        if (y >= 0 && x+1 < w) f = __builtin_fmaf(p[i+1], w01, f);
        if (y+1 < h && x >= 0) f = __builtin_fmaf(p[i+w], w10, f);
        if (y+1 < h && x+1 < w) f = __builtin_fmaf(p[i+w+1], w11, f);
        output[c*area] = f;
    }
}

// NCHW GridSample with align_corners. US3Net warps horizontally, so the
// grid's y coordinate repeats across a scanline. Use its actual FP32 value
// (including BF16 quantization), and refresh whenever it changes.
static void us3_grid(const float *input, const float *grid, float *output,
                     int n, int channels, int h, int w)
{
    const int area = w*h;
    const float sx = 0.5f * (w-1), sy = 0.5f * (h-1);
    float prev_y = -2.f, v = -sy, dy = 0.f;
    int row = -1;
    for (int batch = 0; batch < n; ++batch) {
        for (int k = 0; k < area; ++k, grid += 2) {
            const float u = (grid[0]+1.f) * sx;
            if (grid[1] != prev_y) {
                prev_y = grid[1];
                v = (prev_y+1.f) * sy;
                row = -1;
                if (v >= 0.f && v < h-1) {
                    const int y = (int)v;
                    row = y*w;
                    dy = v-y;
                }
            }
            if (row >= 0 && u >= 0.f && u < w-1) {
                const int x = (int)u;
                const float dx = u-x;
                const float a = (1.f-dx)*(1.f-dy), b = dx*(1.f-dy);
                const float c = (1.f-dx)*dy, d = dx*dy;
                const float *p = input + row + x;
                us3_four(p, output+k, area, w, a,b,c,d);
                if (channels == 8)
                    us3_four(p+4*area, output+k+4*area, area, w, a,b,c,d);
            } else {
                us3_edge(input, output+k, channels, h, w, u,v);
            }
        }
        input += channels*area;
        output += channels*area;
    }
}
