// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#pragma GCC push_options
#pragma GCC optimize ("O3")
#include <stddef.h>
#include "kernels.h"

#define TPU_PROBE_CMD US3_CMD
// comm_main checks the original 1 MiB window before entering the handler.
// Only the two image operations require and check a larger allocation.
#define TPU_PROBE_BYTES US3_LEGACY_BYTES

_Static_assert(sizeof(struct us3_buffer) <= US3_BYTES, "US3 ION layout");
_Static_assert(sizeof(struct us3_control) == 64 &&
               offsetof(struct us3_buffer, input) == 64 &&
               offsetof(struct us3_buffer, grid) == 332864 &&
               offsetof(struct us3_buffer, output) == 499264 &&
               offsetof(struct us3_buffer, packed) == 832064 &&
               offsetof(struct us3_buffer, packed) <= US3_LEGACY_BYTES, "US3 legacy ABI");
_Static_assert(offsetof(struct us3_buffer, valid) % 64 == 0 &&
               offsetof(struct us3_buffer, lut) % 64 == 0 &&
               offsetof(struct us3_buffer, scratch) % 64 == 0, "US3 cache isolation");
_Static_assert(sizeof(struct us3_entry) == 8, "US3 depth table layout");

static int us3_io_fits(uintptr_t base)
{
    return base >= 0x80000000u && base <= 0x8ff40000u - US3_BYTES;
}

// Reuse comm_main's address checks and command ID, not the TPU probe logic.
// This task has no dependency on TPU clocks, register state or driver reset.
static void us3_dispatch(uintptr_t base, int io_space)
{
    struct us3_buffer *b = (void *)base;
    inv_dcache_range(base, sizeof(b->control));
    const struct us3_control m = b->control;
    if (m.magic != US3_MAGIC || m.abi != US3_ABI || !m.sequence) return;
    uint64_t start = GetSysTime();
    int rc = 0;
    if (us3_shape(&m)) {
        unsigned out_bytes = m.n*m.c*m.oh*m.ow*sizeof(float);
        inv_dcache_range((uintptr_t)b->input, m.n*m.c*m.ih*m.iw*sizeof(float));
        if (m.op == US3_GRID) {
            inv_dcache_range((uintptr_t)b->grid, m.n*m.oh*m.ow*2*sizeof(float));
            us3_grid(b->input, b->grid, b->output, m.n, m.c, m.ih, m.iw);
        } else {
            us3_interp(b->input, b->output, m.ih, m.iw, m.oh, m.ow);
        }
        clean_dcache_range((uintptr_t)b->output, out_bytes);
    } else if (m.op == US3_PING) {
        b->control.reserved = io_space ? US3_FEATURE_IO : 0;
    } else if (!io_space || m.reserved != US3_FEATURE_IO) {
        rc = -1;
    } else if (m.op == US3_RECTIFY) {
        inv_dcache_range((uintptr_t)b->reduced, sizeof b->reduced);
        inv_dcache_range((uintptr_t)b->packed, sizeof b->packed);
        us3_rectify(b);
        clean_dcache_range((uintptr_t)b->scratch, sizeof b->scratch);
        clean_dcache_range((uintptr_t)b->rectified, sizeof b->rectified);
    } else if (m.op == US3_DEPTH) {
        inv_dcache_range((uintptr_t)b->input, US3_PIXELS * sizeof(float));
        inv_dcache_range((uintptr_t)b->valid, offsetof(struct us3_buffer, scratch)
                           - offsetof(struct us3_buffer, valid));
        us3_depth(b);
        clean_dcache_range((uintptr_t)b->depth, sizeof b->depth);
    } else {
        rc = -1;
    }
    b->control.ticks = GetSysTime() - start; // 25 MHz
    b->control.status = rc;
    b->control.done = m.sequence;
    clean_dcache_range(base, sizeof(b->control));
}
static inline void c906_tpu_probe(uintptr_t base)
{
    us3_dispatch(base, us3_io_fits(base));
}
#pragma GCC pop_options
