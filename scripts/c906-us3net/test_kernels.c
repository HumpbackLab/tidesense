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
    assert(bytes && bytes <= (uintptr_t)&b+sizeof b-addr && !(addr & 63));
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
    c906_tpu_probe((uintptr_t)&b);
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

int main(void)
{
    b.control.magic = US3_MAGIC;
    b.control.abi = US3_ABI;
    issue(-99,1,0);
    b.control.sequence = 1;
    issue(0,1,1);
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
    puts("US3Net C906 commands and all 7 FP32 tensors passed");
    return 0;
}
