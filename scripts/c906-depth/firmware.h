// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#pragma GCC push_options
#pragma GCC optimize ("O3")
#include "pixels.h"
#include <stddef.h>
_Static_assert(sizeof(struct depth_control)<=TPU_PROBE_CONTROL_BYTES,"depth header");
_Static_assert(DN<=65535,"component index");

static int depth_run(struct depth_buffer *b, unsigned first, unsigned end)
{
    uintptr_t base=(uintptr_t)b;
    for (unsigned i=first;i<end;i++) {
        struct depth_job *j=&b->control.jobs[i];
        if (j->offset<offsetof(struct depth_buffer,programs) || (j->offset&255) ||
            j->bytes<128 || j->bytes>DEPTH_BYTES || j->offset>DEPTH_BYTES-j->bytes ||
            j->addr2<base || j->addr2>=base+DEPTH_BYTES ||
            j->addr3<base || j->addr3>=base+DEPTH_BYTES ||
            (i>=b->control.pool_count && (j->addr4<base || j->addr4>=base+DEPTH_BYTES)))
            return -20;
        if (b->control.sgm && i>=b->control.pool_count &&
            (j->addr5<(uintptr_t)b->grid || j->addr5>=(uintptr_t)b->grid+sizeof(b->grid)))
            return -20;
        struct tpu_probe_dma_header *h=(void *)(base+j->offset);
        // Only the CPU header and segment table are read on C906.
        unsigned max_header=sizeof(*h)+16*sizeof(struct tpu_probe_cpu_desc);
        inv_dcache_range((uintptr_t)h,j->bytes<max_header?j->bytes:max_header);
        h->arraybase[4]=j->addr2;
        h->arraybase[6]=j->addr3;
        h->arraybase_extra[0]=j->addr4;
        h->arraybase_extra[2]=j->addr5;
        b->control.probe.dmabuf_bytes=j->bytes;
        int rc=probe_execute_at(&b->control.probe,base,j->offset);
        clean_dcache_range((uintptr_t)h,128);
        if (rc) return rc;
        b->control.probe.completed++;
    }
    return 0;
}

static void depth_process(uintptr_t base)
{
    if (base>0x8ff40000u-DEPTH_BYTES) return;
    struct depth_buffer *b=(void *)base;
    struct depth_control *c=&b->control;
    int rc=-21;
    uint64_t t=probe_clock(), start=t;
    c->probe.completed=0;
    if (c->abi!=DEPTH_ABI || !c->sequence || !c->pool_count ||
        c->pool_count>=c->count || c->count>DEPTH_TILES) goto done;
    c->probe.timeout_us=10000;
    if (c->sequence==1) {
        inv_dcache_range((uintptr_t)b->map,sizeof(b->map)+sizeof(b->valid)+sizeof(b->mm));
    }
    rc=depth_run(b,0,c->pool_count);
    if (rc) goto done;
    inv_dcache_range((uintptr_t)b->reduced,sizeof(b->reduced));
    c->ticks[0]=probe_clock()-t; t=probe_clock();
    depth_rectify(b);
    c->ticks[1]=probe_clock()-t; t=probe_clock();
    depth_sobel(b);
    clean_dcache_range((uintptr_t)b->filtered,sizeof(b->filtered));
    c->ticks[2]=probe_clock()-t; t=probe_clock();
    rc=depth_run(b,c->pool_count,c->count);
    if (rc) goto done;
    inv_dcache_range((uintptr_t)b->sad,sizeof(b->sad));
    if (c->sgm) inv_dcache_range((uintptr_t)b->grid,sizeof(b->grid));
    c->ticks[3]=probe_clock()-t; t=probe_clock();
    if (c->sgm) depth_sgm(b);
    depth_quality(b);
    depth_convert(b);
    // Return all dirty scratch lines before Linux can release the ION block.
    clean_dcache_range((uintptr_t)b->depth,sizeof(b->depth));
    c->ticks[4]=probe_clock()-t;
    c->done=c->sequence;
done:
    clean_dcache_range((uintptr_t)b->rect,sizeof(b->rect));
    clean_dcache_range((uintptr_t)b->disparity,offsetof(struct depth_buffer,programs)-
                       offsetof(struct depth_buffer,disparity));
    c->probe.status=rc;
    c->probe.total_ticks=probe_clock()-start;
    clean_dcache_range(base,TPU_PROBE_CONTROL_BYTES);
}
#pragma GCC pop_options
