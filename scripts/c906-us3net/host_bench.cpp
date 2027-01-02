// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the actual compiled graph without changing any camera services.
#include <cviruntime.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <time.h>
#include <vector>

namespace {
double millis(clockid_t clk) {
  timespec ts{};
  if (clock_gettime(clk,&ts)) throw std::runtime_error("clock_gettime failed");
  return ts.tv_sec*1000.0+ts.tv_nsec*1e-6;
}
struct Model {
  CVI_MODEL_HANDLE handle=nullptr;
  ~Model() { if (handle) CVI_NN_CleanupModel(handle); }
};
}
int main(int argc,char** argv) try {
  if (argc!=4) {
    std::fprintf(stderr,"usage: %s us3net.cvimodel ITERATIONS output.f32\n",argv[0]);
    return 2;
  }
  int count=std::atoi(argv[2]);
  if (count<1 || count>20000) throw std::runtime_error("Invalid number of iterations");
  Model m;
  CVI_TENSOR *in=nullptr,*out=nullptr;
  int32_t ni=0,no=0;
  if (CVI_NN_RegisterModel(argv[1],&m.handle) ||
      CVI_NN_GetInputOutputTensors(m.handle,&in,&ni,&out,&no) || ni!=2 || no!=1)
    throw std::runtime_error("Failed to load US3Net graph");
  constexpr int h=208,w=320;
  // Grayscale 8 px shift with deterministic, non-constant texture.
  for (int i=0;i<2;i++) {
    auto tensor=CVI_NN_GetTensorByName(i?"right":"left",in,ni);
    if (!tensor || tensor->fmt!=CVI_FMT_FP32 || CVI_NN_TensorSize(tensor)!=3*h*w*sizeof(float))
      throw std::runtime_error("Invalid US3Net input");
    auto pixels=static_cast<float*>(CVI_NN_TensorPtr(tensor));
    if (!pixels) throw std::runtime_error("Missing input memory");
    const float mean[]={.485f,.456f,.406f},sd[]={.229f,.224f,.225f};
    for (int c=0;c<3;c++) for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
      unsigned v=y*w+x+i*8u;
      v=(v^(v>>16))*0x7feb352du;
      v=(v^(v>>15))*0x846ca68bu;
      v^=v>>16;
      pixels[(c*h+y)*w+x]=y<8 ? 0.f : ((v&255)/255.f-mean[c])/sd[c];
    }
  }
  if (out->fmt!=CVI_FMT_FP32 || CVI_NN_TensorSize(out)!=h*w*sizeof(float))
    throw std::runtime_error("Invalid US3Net output");
  auto run=[&]{
    if (CVI_NN_Forward(m.handle,in,2,out,1)) throw std::runtime_error("Forward failed");
  };
  run();
  auto cpu=millis(CLOCK_PROCESS_CPUTIME_ID),start=millis(CLOCK_MONOTONIC);
  for (int i=0;i<count;i++) run();
  double wall=millis(CLOCK_MONOTONIC)-start;
  cpu=millis(CLOCK_PROCESS_CPUTIME_ID)-cpu;
  auto disp=static_cast<const float*>(CVI_NN_TensorPtr(out));
  if (!disp || !std::all_of(disp,disp+h*w,[](float f){return std::isfinite(f);}))
    throw std::runtime_error("Invalid disparity");
  FILE* f=std::fopen(argv[3],"wb");
  if (!f || std::fwrite(disp,sizeof(float),h*w,f)!=h*w || std::fclose(f))
    throw std::runtime_error("Cannot write output");
  std::vector<float> center;
  for (int y=58;y<158;y++) center.insert(center.end(),disp+y*w+80,disp+y*w+240);
  std::sort(center.begin(),center.end());
  std::printf("US3Net graph n=%d +1 warmup wall_ms=%.3f cpu_ms=%.3f fps=%.3f median_px=%.5f\n",
              count,wall/count,cpu/count,1000.*count/wall,center[center.size()/2]);
  return 0;
} catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
