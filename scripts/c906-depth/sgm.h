// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "shared.h"

// Two horizontal paths on the 8 x 6 sample grid. The local cost is a sum
// over 225 XSobel differences (0..62). Even 2*(13950+P2) fits in uint16_t.
enum { SGM_P1=110, SGM_P2=600, SGM_MARGIN=10, SGM_LOCAL_MARGIN=4, SGM_COST_LIMIT=225*12, SGM_STRONG_PERCENT=70 };

static inline int sgm_min(int a,int b) { return a<b ? a : b; }

static inline void depth_sgm(struct depth_buffer *b)
{
    for (int y=0; y<SGM_ROWS; ++y) {
        for (int dir=1; dir>=-1; dir-=2) {
            // First pixel has no incoming penalty. Sentinel lanes prevent
            // transitions from disparity 31 to 0 across the array boundary.
            uint16_t *prev=b->path[0]+1, *next=b->path[1]+1;
            prev[-1]=next[-1]=prev[SGM_D]=next[SGM_D]=32767;
            for (int d=0; d<SGM_D; ++d) prev[d]=0;
            int min_prev=0;
            for (int x=dir>0 ? 0 : SGM_COLS-1; (unsigned)x<SGM_COLS; x+=dir) {
                const uint16_t *cost=b->grid[y][x];
                int best=32767, winner=0;
                int min_next=32767;
                for (int d=0; d<SGM_D; ++d) {
                    int adjacent=sgm_min(prev[d-1],prev[d+1])+SGM_P1;
                    int pen=sgm_min(sgm_min(prev[d],adjacent)-min_prev,SGM_P2);
                    int value=cost[d]+pen;
                    next[d]=value;
                    min_next=sgm_min(min_next,value);
                    if (dir>0) b->forward[x][d]=value;
                    else {
                        int score=value+b->forward[x][d];
                        b->forward[x][d]=score;
                        if (score<best) { best=score; winner=d; }
                    }
                }
                if (dir<0) {
                    int other=32767, total=0;
                    for (int d=0; d<SGM_D; ++d) {
                        total+=cost[d];
                        if (d<winner-1 || d>winner+1)
                            other=sgm_min(other,b->forward[x][d]);
                    }
                    b->guide[y][x]=winner>0 && winner<SGM_D-1 &&
                        other*100>best*(100+SGM_MARGIN) ? winner : 255;
                    b->strong[y][x]=cost[winner]*SGM_D*100<=total*SGM_STRONG_PERCENT ?
                        b->guide[y][x] : 255;
                }
                min_prev=min_next;
                uint16_t *tmp=prev; prev=next; next=tmp;
            }
        }
    }
    // Smoothness alone can select a plausible path through uncorrelated
    // low-contrast noise. Require independent evidence from the local cost
    // curve here or on an adjacent scanline with the same surface.
    for (int y=0; y<SGM_ROWS; ++y) {
        for (int x=0; x<SGM_COLS; ++x) {
            int d=b->guide[y][x];
            if (d==255 || b->strong[y][x]==d) continue;
            if (y>0 && (unsigned)(b->strong[y-1][x]+1-d)<=2u) continue;
            if (y+1<SGM_ROWS && (unsigned)(b->strong[y+1][x]+1-d)<=2u) continue;
            b->guide[y][x]=255;
        }
    }
}
