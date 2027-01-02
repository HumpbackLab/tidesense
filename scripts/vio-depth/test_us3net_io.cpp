// SPDX-License-Identifier: GPL-3.0-or-later
// No camera, OpenCV or TPU needed.
#include "us3net_io.hpp"
#include <vector>
#include <cstdio>
#include <random>

int main() {
  using namespace us3;
  constexpr int stride=width+9;
  std::vector<uint8_t> input(height*stride);
  for (unsigned i=0;i<input.size();++i) input[i]=uint8_t(i*7);
  std::vector<float> tensor(3*plane,1.f);
  Encoder encoder;
  encoder.encode(input.data(),stride,tensor.data());
  const float mean[]={.485f,.456f,.406f},sd[]={.229f,.224f,.225f};
  for (int c=0;c<3;++c) for (int y=0;y<height+pad;++y) for (int x=0;x<width;++x) {
    float expected=y<pad ? 0.f : (input[(y-pad)*stride+x]/255.f-mean[c])/sd[c];
    if (tensor[c*plane+y*width+x]!=expected) return 1;
  }
  // Exhaust every BF16 bit pattern (including NaN and infinities) as well
  // as unquantized FP32 inputs and random holes in the calibration masks.
  std::mt19937 rng(10);
  for (double scale:{37.,8040.1,15122.5,321782.}) {
    DepthTable table(scale);
    float disp[width];
    uint16_t depth[width];
    uint8_t a[width],b[width];
    for (int r=0;r<600;++r) {
      for (int x=0;x<width;++x) {
        uint32_t bits=uint32_t(r*width+x)<<16;
        std::memcpy(&disp[x],&bits,4);
        if (r>=300) disp[x]=float(rng()%330000)/1000.f;
        a[x]=r<210 || rng()%5;
        b[x]=r<210 || rng()%4;
      }
      table.convert(disp,a,b,depth);
      for (int x=0;x<width;++x) {
        uint16_t expected=0;
        float d=disp[x];
        if (a[x] && d>0 && d<=x) {
          double u=x-double(d),z=scale/d;
          if (b[int(u)] && b[int(std::ceil(u))] && z>=1 && z<=65535)
            expected=uint16_t(std::lround(z));
        }
        if (depth[x]!=expected) {
          std::fprintf(stderr,"row %d column %d d=%g: got %u expected %u\n",r,x,d,depth[x],expected);
          return 2;
        }
      }
    }
  }
  std::puts("US3Net input tensor and depth conversion match scalar reference");
  return 0;
}
