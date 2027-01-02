// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#pragma GCC push_options
#pragma GCC optimize ("O3")
#include <stddef.h>
#include "kernels.h"

#define TPU_PROBE_CMD US3_CMD
#define TPU_PROBE_BYTES US3_BYTES

_Static_assert(sizeof(struct us3_buffer) <= US3_BYTES, "US3 ION layout");
_Static_assert(sizeof(struct us3_control) == 64 &&
               offsetof(struct us3_buffer, grid) % 64 == 0 &&
               offsetof(struct us3_buffer, output) % 64 == 0, "US3 cache isolation");

// Reuse comm_main's address checks and command ID, not the TPU probe logic.
// This task has no dependency on TPU clocks, register state or driver reset.
static void c906_tpu_probe(uintptr_t base)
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
    } else if (m.op != US3_PING) {
        rc = -1;
    }
    b->control.ticks = GetSysTime() - start; // 25 MHz
    b->control.status = rc;
    b->control.done = m.sequence;
    clean_dcache_range(base, sizeof(b->control));
}
#pragma GCC pop_options
