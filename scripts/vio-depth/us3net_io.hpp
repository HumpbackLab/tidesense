// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../c906-us3net/shared.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace us3 {
constexpr int width=320,height=200,pad=8,plane=width*(height+pad);

// The sensor is mono8 but the exported network expects normalized RGB.
// Keep the three values for each possible pixel adjacent in L1.
class Encoder {
  alignas(16) float lut[256][4];
 public:
  Encoder() {
    for (int i=0;i<256;i++) {
      float x=i/255.f;
      lut[i][0]=(x-.485f)/.229f;
      lut[i][1]=(x-.456f)/.224f;
      lut[i][2]=(x-.406f)/.225f;
      lut[i][3]=0;
    }
  }
  void encode(const uint8_t* src,size_t stride,float* dst) const {
    for (int c=0;c<3;++c) std::fill_n(dst+c*plane,width*pad,0.f);
    dst+=width*pad;
    for (int y=0;y<height;++y) {
      auto row=src+y*stride;
#if defined(__aarch64__) && defined(__ARM_NEON)
      // Four independent LUT loads, then transpose RGBx to three planes.
      static_assert(width%4==0,"US3Net requires groups of four pixels");
      for (int x=0;x<width;x+=4) {
        auto a=vld1q_f32(lut[row[x]]), b=vld1q_f32(lut[row[x+1]]);
        auto c=vld1q_f32(lut[row[x+2]]), d=vld1q_f32(lut[row[x+3]]);
        auto ac=vzip1q_f32(a,c), bd=vzip1q_f32(b,d);
        vst1q_f32(dst+x,vzip1q_f32(ac,bd));
        vst1q_f32(dst+plane+x,vzip2q_f32(ac,bd));
        vst1q_f32(dst+plane*2+x,vzip1q_f32(vzip2q_f32(a,c),vzip2q_f32(b,d)));
      }
#else
      for (int x=0;x<width;++x) {
        auto p=lut[row[x]];
        dst[x]=p[0];
        dst[plane+x]=p[1];
        dst[plane*2+x]=p[2];
      }
#endif
      dst+=width;
    }
  }
};

class DepthTable {

  // Every positive BF16 disparity in [1/256,320] is tabulated exactly.
  // Other FP32 models retain the scalar path without truncation.
  static constexpr unsigned first=US3_LUT_FIRST,last=US3_LUT_LAST;
  alignas(8) us3_entry entries[last-first+1];
  const double scale;
  uint16_t mm(double d) const {
    const double z=scale/d;
    return z>=1 && z<=65535 ? uint16_t(std::lround(z)) : 0;
  }
 public:
  explicit DepthTable(double scale):scale(scale) {
    for (uint32_t i=first;i<=last;++i) {
      uint32_t bits=i<<16;
      float d;
      std::memcpy(&d,&bits,sizeof(d));
      entries[i-first]={mm(d),uint16_t(d),uint16_t(std::ceil(d)),0};
    }
  }

  const us3_entry* table() const { return entries; }
  double factor() const { return scale; }
  void convert(const float* disp,const uint8_t* ref,const uint8_t* target,uint16_t* out) const {
    for (int x=0;x<width;++x) {
      if (!ref[x]) { out[x]=0; continue; }
      uint32_t bits;
      std::memcpy(&bits,disp+x,sizeof(bits));
      unsigned key=(bits>>16)-first;
      if (!(bits & 0xffff) && key<=last-first) {
        auto e=entries[key];
        // floor(x-d) == x-ceil(d), and ceil(x-d) == x-floor(d).
        out[x]=(x>=e.hi && target[x-e.hi] && target[x-e.lo]) ? e.mm : 0;
      } else {
        out[x]=0;
        float d=disp[x];
        if (!(d>0 && d<=x)) continue;
        double u=x-double(d);
        if (target[int(u)] && target[int(std::ceil(u))]) out[x]=mm(d);
      }
    }
  }
};
} // namespace us3
