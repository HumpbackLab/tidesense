// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "sgm.h"

// Fixed-point bilinear remap. Interior pixels use a linear index and Q5
// fractions. The rare border path uses biased coordinates and zero padding.
static inline int depth_sample(const uint8_t *p, int x, int y)
{
    return (unsigned)x < DW && (unsigned)y < DH ? p[y*DW+x] : 0;
}

static void depth_rectify(struct depth_buffer *b)
{
    for (int s=0;s<2;s++) {
        const uint8_t *src=b->reduced[s];
        for (int i=0;i<DN;i++) {
            uint32_t m=b->map[s][i];
            int fx=(m>>16)&31, fy=(m>>21)&31;
            int a,c,d,e;
            if (!(m>>31)) {
                const uint8_t *p=src+(m&65535);
                a=p[0]; c=p[1]; d=p[DW]; e=p[DW+1];
            } else {
                int x=(m&511)-1, y=((m>>9)&127)+((m>>26)&1)*128-1;
                a=depth_sample(src,x,y); c=depth_sample(src,x+1,y);
                d=depth_sample(src,x,y+1); e=depth_sample(src,x+1,y+1);
            }
            int top=a*32+(c-a)*fx, bottom=d*32+(e-d)*fx;
            b->rect[s][i]=(top*32+(bottom-top)*fy+512)>>10;
        }
    }
}

static void depth_sobel(struct depth_buffer *b)
{
    for (int s=0;s<2;s++) for (int y=0;y<DH;y++) {
        const uint8_t *r=b->rect[s]+DW*y;
        const uint8_t *a=r+(y?-DW:DW), *c=r+(y==DH-1?-DW:DW);
        uint8_t *o=b->filtered[s]+DW*y;
        o[0]=o[DW-1]=31;
        for (int x=1;x<DW-1;x++) {
            int v=a[x+1]-a[x-1]+2*(r[x+1]-r[x-1])+c[x+1]-c[x-1];
            o[x]=v>31?62:v< -31?0:v+31;
        }
    }
}

static inline int depth_abs(int x) { return x<0?-x:x; }
static inline int depth_cost(const struct depth_buffer *b,int plane,int i)
{
    return b->sad[plane][i]+256*b->sad[plane+1][i];
}

// Every 15x15 support contains an aligned 8x8 block. On strongly textured
// images a lower bound of 10 in each block proves that all windows pass.
// Fall back to the full rolling sum as soon as a block fails this test.
static int depth_textured(const uint8_t *f)
{
    for (int y=0;y<DH;y+=8) for (int x=32;x<DW;x+=8) {
        int sum=0;
        for (int row=0;row<8 && sum<10;row++) {
            const uint8_t *p=f+(y+row)*DW+x;
            for (int j=0;j<8;j++) sum+=depth_abs(p[j]-31);
        }
        if (sum<10) return 0;
    }
    return 1;
}

// Match the Q4 rounding, texture, uniqueness and reverse consistency gates
// of DepthPipeline::quality. Rolling sums avoid a full-frame integral image.
static void depth_quality(struct depth_buffer *b)
{
    const uint8_t *f=b->filtered[0];
    int textured=depth_textured(f);
    for (int i=0;i<DN;i++) b->disparity[i]=-16;
    for (int x=0;x<DW;x++) b->energy[x]=0;
    for (int y=0;y<DH;y++) {
        int sum=0;
        if (!textured) for (int x=0;x<DW;x++) {
            int i=y*DW+x;
            int energy=b->energy[x]+depth_abs(f[i]-31);
            if (y>=15) energy-=depth_abs(f[i-15*DW]-31);
            b->energy[x]=energy;
        }
        if (y<14) continue;
        for (int x=0;x<DW;x++) {
            b->reverse[x]=-16;
            b->reverse_cost[x]=65535;
        }
        int row=(y-7)*DW;
        if (!textured) for (int x=31;x<45;x++) sum+=b->energy[x];
        for (int x=38;x<DW-7;x++) {
            if (!textured) {
                sum+=b->energy[x+7];
                if (x>38) sum-=b->energy[x-8];
                if (sum<10) continue;
            }
            int i=row+x, d=b->sad[2][i];
            if (!d || d>=31) continue;
            int cost=depth_cost(b,0,i);
            int other_cost=depth_cost(b,7,i);
            if (other_cost*100<=cost*115) {
                // A confident path can support a weaker local winner. Never
                // paint a grid disparity into a pixel without local evidence.
                if (!b->control.sgm || cost>SGM_COST_LIMIT || other_cost*100<=cost*(100+SGM_LOCAL_MARGIN) ||
                    depth_abs(b->guide[(y-14)/6][(x-38)/8]-d)>1) continue;
            }
            int minus=depth_cost(b,3,i), plus=depth_cost(b,5,i);
            if (minus<cost || plus<cost) continue;
            int denom=minus+plus-2*cost+depth_abs(minus-plus);
            int q=(d*256+(minus-plus)*256/(denom?denom:1)+15)>>4;
            b->disparity[i]=q;
            int other=x-((q+8)>>4);
            if (cost<b->reverse_cost[other]) {
                b->reverse_cost[other]=cost;
                b->reverse[other]=q;
            }
        }
        for (int x=38;x<DW-7;x++) {
            int q=b->disparity[row+x];
            if (q<0) continue;
            int a=b->reverse[x-(q>>4)], c=b->reverse[x-((q+15)>>4)];
            if (a>=0 && c>=0 && depth_abs(a-q)>16 && depth_abs(c-q)>16)
                b->disparity[row+x]=-16;
        }
    }
}


// Negative roots store the size of each four-connected component. Scan in
// row order to avoid random queue accesses on large, textured surfaces.
static inline int depth_root(int32_t *parent,int id)
{
    while (parent[id]>0) {
        int next=parent[id];
        if (parent[next]>0) parent[id]=parent[next];
        id=next;
    }
    return id;
}

static void depth_convert(struct depth_buffer *b)
{
    int32_t *parent=b->components;
    uint16_t *labels=b->depth;
    const int16_t *q=b->disparity;
    int count=0;
    // Only x in [38,312] and y in [7,192] may have positive disparities.
    for (int i=0;i<DN;i++) {
        int d=q[i];
        if (d<0) { labels[i]=0; continue; }
        int id=0;
        if (labels[i-1] && depth_abs(q[i-1]-d)<=32)
            id=depth_root(parent,labels[i-1]);
        if (labels[i-DW]!=id && labels[i-DW] && depth_abs(q[i-DW]-d)<=32) {
            int up=depth_root(parent,labels[i-DW]);
            if (!id) id=up;
            else if (id!=up) {
                if (parent[id]>parent[up]) { int swap=id; id=up; up=swap; }
                parent[id]+=parent[up];
                parent[up]=id;
            }
        }
        if (!id) { id=++count; parent[id]=0; }
        parent[id]--;
        labels[i]=id;
    }
    for (int i=0;i<DN;i++) {
        int id=labels[i];
        if (!id) continue;
        int d=q[i];
        labels[i]=parent[depth_root(parent,id)]< -100 &&
                  b->valid[0][i] && b->valid[1][i-(d>>4)] &&
                  b->valid[1][i-((d+15)>>4)] ? b->mm[d] : 0;
    }
}
