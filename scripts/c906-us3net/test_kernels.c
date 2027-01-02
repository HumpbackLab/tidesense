// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the same command dispatcher as the board. The host substitutes
// clock/cache operations only, validating all requested ION ranges.
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "shared.h"

static _Alignas(64) struct us3_buffer b;
static int reads, writes;
static uint64_t GetSysTime(void) { static uint64_t t; return ++t; }
static void check_range(uintptr_t addr, size_t bytes)
{
    assert(addr >= (uintptr_t)&b && addr < (uintptr_t)&b+sizeof b);
    // FreeRTOS rounds the end up to a complete cache line. Even for
    // smaller tensors this may not reach into the next buffer.
    const size_t rounded = (bytes+63) & ~(size_t)63;
    const uintptr_t end = addr + rounded;
    assert(bytes && rounded >= bytes && end <= (uintptr_t)&b+sizeof b && !(addr & 63));
    if (addr == (uintptr_t)&b) {
        assert(bytes == sizeof b.control);
        return;
    }
    if (b.control.op == US3_RECTIFY) {
        assert((addr == (uintptr_t)b.reduced && bytes == sizeof b.reduced) ||
               (addr == (uintptr_t)b.packed && end == (uintptr_t)b.valid) ||
               (addr == (uintptr_t)b.rectified && bytes == sizeof b.rectified) ||
               (addr == (uintptr_t)b.scratch && bytes == sizeof b.scratch));
    } else if (b.control.op == US3_DEPTH) {
        assert((addr == (uintptr_t)b.input && bytes == US3_PIXELS*sizeof(float)) ||
               (addr == (uintptr_t)b.valid && end == (uintptr_t)b.scratch) ||
               (addr == (uintptr_t)b.depth && bytes == sizeof b.depth));
    } else {
        assert(end <= (uintptr_t)&b + US3_LEGACY_BYTES);
        assert((addr == (uintptr_t)b.input && end <= (uintptr_t)b.grid) ||
               (addr == (uintptr_t)b.grid && end <= (uintptr_t)b.output) ||
               (addr == (uintptr_t)b.output && end <= (uintptr_t)b.packed));
    }
}
static void inv_dcache_range(uintptr_t addr, size_t bytes)
{
    check_range(addr, bytes);
    ++reads;
}
static void clean_dcache_range(uintptr_t addr, size_t bytes)
{
    check_range(addr, bytes);
    ++writes;
}
#include "firmware.h"

static void issue(int status, int expected_reads, int expected_writes)
{
    reads = writes = 0;
    b.control.done = 0;
    b.control.status = -99;
    b.control.ticks = 0;
    // Run all legacy tensor commands without the extension window.
    us3_dispatch((uintptr_t)&b, !us3_shape(&b.control));
    assert(b.control.status == status);
    assert(reads == expected_reads && writes == expected_writes);
    if (writes) {
        assert(b.control.done == b.control.sequence);
        assert(b.control.ticks > 0);
    } else assert(!b.control.done);
}

static void resize_test(int ih, int iw, int oh, int ow)
{
    b.control = (struct us3_control){.magic=US3_MAGIC, .abi=US3_ABI, .sequence=7,
        .op=US3_INTERP, .n=1, .c=1, .ih=ih, .iw=iw, .oh=oh, .ow=ow};
    issue(0,2,2);
    float ry = (float)(ih-1)/(oh-1), rx = (float)(iw-1)/(ow-1);
    for (int i = 0; i < oh*ow; ++i) {
        float v = ry*(i/ow), u = rx*(i%ow);
        int y = (int)v, x = (int)u;
        int dx = x < iw-1, dy = y < ih-1 ? iw : 0;
        const float *a = b.input+y*iw+x;
        float r0 = fmaf(1.f-(u-x), a[0], (u-x)*a[dx]);
        float r1 = fmaf(1.f-(u-x), a[dy], (u-x)*a[dy+dx]);
        float reference = fmaf(1.f-(v-y), r0, (v-y)*r1);
        assert(reference == b.output[i]);
    }
}

static void grid_test(int c, int h, int w)
{
    b.control = (struct us3_control){.magic=US3_MAGIC, .abi=US3_ABI, .sequence=3,
        .op=US3_GRID, .n=5, .c=c, .ih=h, .iw=w, .oh=h, .ow=w};
    // Mix interior, boundaries, partial coverage, far outside and a NaN.
    for (int i = 0; i < 5*h*w; ++i) {
        b.grid[2*i] = (float)((i*127)%1999-999)/947.f;
        // One batch uses varying y, the others mimic US3Net's repeated
        // scanline coordinate with quantization away from integer rows.
        b.grid[2*i+1] = i < h*w ? (float)((i*71)%1999-999)/947.f
                                : (float)((i/w)%h)*2.f/(h-1)-.999f;
    }
    const float cases[] = {-1,-1, 1,1, 1,-1, -1,1, 0,0, -1.01f,-1.01f,
                           1.01f,1.01f, -5,5, 2,-2, NAN,0, 0,INFINITY};
    memcpy(b.grid, cases, sizeof cases);
    issue(0,3,2);
    for (int i = 0; i < 5*c*h*w; ++i) {
        int index = i/(c*h*w)*h*w+i%(h*w);
        float u = (b.grid[2*index]+1.f)*.5f*(w-1);
        float v = (b.grid[2*index+1]+1.f)*.5f*(h-1);
        float reference = 0.f;
        if (isfinite(u) && isfinite(v)) {
            int x = (int)floorf(u), y = (int)floorf(v);
            for (int j = 0; j < 2; ++j) for (int k = 0; k < 2; ++k) {
                if (x+k < 0 || x+k >= w || y+j < 0 || y+j >= h) continue;
                float weight = (k ? u-x : 1.f-(u-x))*(j ? v-y : 1.f-(v-y));
                reference = fmaf(b.input[i/(h*w)*h*w+(y+j)*w+x+k], weight, reference);
            }
        }
        assert(reference == b.output[i]);
    }
}

static int pixel(int side, int x, int y)
{
    if ((unsigned)x >= 320u || (unsigned)y >= 200u) return 0;
    return b.reduced[side][320*y+x];
}

static void rectify_test(void)
{
    b.control = (struct us3_control){.magic=US3_MAGIC, .abi=US3_ABI, .sequence=20,
        .op=US3_RECTIFY, .reserved=US3_FEATURE_IO};
    for (unsigned side = 0; side < 2; ++side) {
        for (unsigned i = 0; i < US3_PIXELS; ++i) {
            b.reduced[side][i] = (uint8_t)(i*253 + i/320 + side*199);
            unsigned x = (i*37 + side) % 321, y = (i*13 + side) % 201;
            // Exhaustively verify byte order across word and row
            // boundaries on one side, then vary both weights on the other.
            b.packed[side][i] = side ? (322*y+x) | (((i*627+side)&1023)<<16)
                                      : (i/320+1)*322+(i%320+1);
        }
    }
    b.packed[1][0] = 0;
    b.packed[1][1] = 0xffffffffu;
    b.packed[1][3] = 1023u<<16;
    b.packed[1][2] = (322u*200+320) | (1023u<<16);
    memset(b.scratch, 255, sizeof b.scratch);
    issue(0,3,3);
    assert(!memcmp(b.reduced[0], b.rectified[0], US3_PIXELS));
    for (unsigned i = 0; i < sizeof b.scratch; ++i)
        assert(b.scratch[i] == pixel(1, (int)(i%322)-1, (int)(i/322)-1));
    for (unsigned side = 0; side < 2; ++side) {
        for (unsigned i = 0; i < US3_PIXELS; ++i) {
            uint32_t m = b.packed[side][i];
            int x = (int)((m&65535)%322)-1, y = (int)((m&65535)/322)-1;
            int a = (m>>16)&31, c = (m>>21)&31;
            int up = (32-a)*pixel(side,x,y) + a*pixel(side,x+1,y);
            int down = (32-a)*pixel(side,x,y+1) + a*pixel(side,x+1,y+1);
            assert(b.rectified[side][i] == (up*(32-c) + down*c + 512)/1024);
        }
    }
}

static uint16_t reference_mm(double d)
{
    double z = b.scale/d;
    return z >= 1. && z <= 65535. ? (uint16_t)lround(z) : 0;
}

static void depth_test(void)
{
    b.control = (struct us3_control){.magic=US3_MAGIC, .abi=US3_ABI, .sequence=21,
        .op=US3_DEPTH, .reserved=US3_FEATURE_IO};
    b.scale = 8000.25;
    for (uint32_t i = US3_LUT_FIRST; i <= US3_LUT_LAST; ++i) {
        union { uint32_t bits; float d; } value = { i<<16 };
        b.lut[i-US3_LUT_FIRST] = (struct us3_entry){
            reference_mm(value.d), (uint16_t)value.d, (uint16_t)ceilf(value.d), 0};
    }
    const float special[] = {0, -1, .001f, INFINITY, NAN, 1.99f, 7.8125f, 319.f, 319.1f, 42.12503f};
    for (unsigned i = 0; i < US3_PIXELS; ++i) {
        union { uint32_t bits; float d; } value = {(US3_LUT_FIRST+i%2081)<<16};
        b.input[i] = i%3 ? value.d : (i%320 + 0.71f)*.9f;
        if (i < 320) b.input[i] = special[i%10];
        b.valid[0][i] = i % 7 != 0;
        b.valid[1][i] = i % 13 != 0;
    }
    issue(0,3,2);
    for (unsigned i = 0; i < US3_PIXELS; ++i) {
        const double d = b.input[i];
        unsigned x = i%320;
        uint16_t expected = 0;
        if (b.valid[0][i] && d > 0 && d <= x) {
            const uint8_t *t = b.valid[1] + i-x;
            if (t[(int)(x-d)] && t[(int)ceil(x-d)]) expected = reference_mm(d);
        }
        assert(b.depth[i] == expected);
    }

    // A malformed table must not cause a read before the target row,
    // even when the other offset in the same entry is valid.
    memset(b.valid, 255, sizeof b.valid);
    b.lut[0x3f80-US3_LUT_FIRST] = (struct us3_entry){1, UINT16_MAX, 1, 0};
    b.lut[0x4000-US3_LUT_FIRST] = (struct us3_entry){1, 2, UINT16_MAX, 0};
    for (unsigned i = 0; i < US3_PIXELS; ++i) b.input[i] = i%2 ? 1.f : 2.f;
    issue(0,3,2);
    for (unsigned i = 0; i < US3_PIXELS; ++i) assert(b.depth[i] == 0);
}

int main(void)
{
    b.control.magic = US3_MAGIC;
    b.control.abi = US3_ABI;
    issue(-99,1,0);
    b.control.sequence = 1;
    issue(0,1,1);
    assert(b.control.reserved == US3_FEATURE_IO);
    assert(us3_io_fits(0x8ff40000u-US3_BYTES));
    assert(!us3_io_fits(0x8ff40000u-US3_BYTES+64));
    assert(!us3_io_fits(0x7ffff000u));
    // PING from a legacy host has only the original memory window.
    us3_dispatch((uintptr_t)&b, 0);
    assert(b.control.reserved == 0 && b.control.status == 0);
    b.control.op = US3_DEPTH;
    issue(-1,1,1);
    b.control.reserved = US3_FEATURE_IO;
    us3_dispatch((uintptr_t)&b, 0);
    assert(b.control.status == -1);
    ++b.control.abi;
    issue(-99,1,0);
    --b.control.abi;
    b.control.op = US3_GRID;
    b.control.n = 5;
    b.control.c = 4;
    b.control.ih = b.control.oh = 52;
    b.control.iw = 80;
    b.control.ow = 81;
    issue(-1,1,1);
    b.control.op = UINT32_MAX;
    issue(-1,1,1);
    for (size_t i = 0; i < sizeof b.input/sizeof(float); ++i)
        b.input[i] = (float)((int)((i*773)%3451)-1725)/53.f;
    resize_test(13,20,208,320);
    resize_test(208,320,26,40);
    grid_test(8,26,40);
    resize_test(26,40,208,320);
    resize_test(208,320,52,80);
    grid_test(4,52,80);
    resize_test(52,80,208,320);
    b.control.c = UINT32_MAX;
    issue(-1,1,1);
    rectify_test();
    depth_test();
    puts("US3Net C906 commands, 7 FP32 tensors, rectification and depth passed");
    return 0;
}
