// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../vio-compare/probes/c906-tpu/shared.h"
#define DEPTH_BYTES (8u*1024u*1024u)
#define DEPTH_IOCTL _IOW('T', 7, probe_u32)
#define DEPTH_OPERATION 7u
#define DEPTH_ABI 0x44500003u
#ifndef __KERNEL__
#define DW 320
#define DH 200
#define DN (DW*DH)
#define DEPTH_TILES 32
#define SGM_D 32
#define SGM_COLS 35
#define SGM_ROWS 31
struct depth_job {
    uint32_t offset, bytes, addr2, addr3, addr4, addr5;
};
struct depth_control {
    struct tpu_probe_control probe;
    uint32_t abi, sequence, done, pool_count, count, sgm;
    struct depth_job jobs[DEPTH_TILES];
    uint64_t ticks[5];
};
// Isolate shared cache lines by owner. Only raw, depth and control cross
// the mailbox on each frame. Map coordinates are packed by the A53 once.
struct depth_buffer {
    union { struct depth_control control; uint8_t header[TPU_PROBE_CONTROL_BYTES]; };
    uint8_t raw[2][4*DN];
    uint16_t depth[DN];
    uint32_t map[2][DN];
    uint8_t valid[2][DN];
    uint16_t mm[512];
    uint8_t reduced[2][DN], rect[2][DN], filtered[2][DN], sad[9][DN];
    // TPU output, one contiguous D32 vector per sampled matching window.
    uint16_t grid[SGM_ROWS][SGM_COLS][SGM_D];
    int16_t disparity[DN] __attribute__((aligned(64)));
    int32_t components[DN];
    uint16_t energy[DW], reverse_cost[DW];
    int16_t reverse[DW];
    uint16_t path[2][SGM_D+2], forward[SGM_COLS][SGM_D];
    uint8_t guide[SGM_ROWS][SGM_COLS], strong[SGM_ROWS][SGM_COLS];
    uint8_t programs[1] __attribute__((aligned(256)));
};
#endif
