// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// CPU-only firmware uses the existing IP_SYSTEM mailbox slot. The payload
// magic is distinct from the exclusive TPU firmware, including for pings.
#define US3_CMD 0x4e
#define US3_MAGIC 0x55533343u
#define US3_ABI 1u
#define US3_LEGACY_BYTES (1024u * 1024u)
#define US3_BYTES (2u * US3_LEGACY_BYTES)
#define US3_FEATURE_IO 1u
#define US3_PIXELS 64000u
#define US3_LUT_FIRST 0x3b80u
#define US3_LUT_LAST 0x43a0u
#define US3_PING 0u
#define US3_INTERP 1u
#define US3_GRID 2u
#define US3_RECTIFY 3u
#define US3_DEPTH 4u

#ifndef __KERNEL__
#include <stdint.h>
struct us3_control {
    uint32_t magic, abi, sequence, op;
    uint32_t n, c, ih, iw, oh, ow;
    uint32_t done;
    int32_t status;
    uint64_t ticks, reserved;
};
// BF16 disparity table, indexed by the upper half of the IEEE float.
struct us3_entry {
    uint16_t mm, lo, hi, pad;
};
// Keep all ABI 1 tensor offsets stable. PING only accesses the control
// line and advertises US3_FEATURE_IO in reserved. New commands must echo
// that bit with a 2 MiB allocation. Calibration tables are immutable
// between calls. valid[0] is the reference, valid[1] the target.
struct us3_buffer {
    struct us3_control control;
    union {
        float input[5*4*52*80];
        uint8_t reduced[2][US3_PIXELS];
    };
    float grid[5*52*80*2];
    union {
        float output[5*4*52*80];
        uint8_t rectified[2][US3_PIXELS];
        uint16_t depth[US3_PIXELS];
    };
    uint32_t packed[2][US3_PIXELS];
    uint8_t valid[2][US3_PIXELS];
    struct us3_entry lut[US3_LUT_LAST-US3_LUT_FIRST+1];
    double scale;
    uint8_t scratch[65536+384] __attribute__((aligned(64)));
};

// Limit the mailbox to the five interpolation and two grid shapes of the
// 320x208 model. This also bounds every cache operation and tensor index.
static inline int us3_shape(const struct us3_control *m)
{
    if (m->op == US3_INTERP && m->n == 1 && m->c == 1) {
        if (m->oh == 208 && m->ow == 320)
            return (m->ih == 13 && m->iw == 20) || (m->ih == 26 && m->iw == 40) ||
                   (m->ih == 52 && m->iw == 80);
        return m->ih == 208 && m->iw == 320 &&
               ((m->oh == 26 && m->ow == 40) || (m->oh == 52 && m->ow == 80));
    }
    return m->op == US3_GRID && m->n == 5 && m->oh == m->ih && m->ow == m->iw &&
           ((m->c == 8 && m->ih == 26 && m->iw == 40) ||
            (m->c == 4 && m->ih == 52 && m->iw == 80));
}
#endif
