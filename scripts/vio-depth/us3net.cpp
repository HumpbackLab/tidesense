// SPDX-License-Identifier: GPL-3.0-or-later
#include "us3net.hpp"
#include <cviruntime.h>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <time.h>

namespace {
constexpr int width=320,height=200,pad=8,plane=width*(height+pad);
double ms(clockid_t clock=CLOCK_MONOTONIC) {
  timespec ts{};
  if (clock_gettime(clock,&ts)) throw std::runtime_error("clock_gettime");
  return ts.tv_sec*1000.0+ts.tv_nsec*1e-6;
}
bool constantImage(const cv::Mat& image) {
  double min,max;
  cv::minMaxLoc(image,&min,&max);
  return min==max;
}
void checkTensor(CVI_TENSOR* t,int channels) {
  if (!t || t->fmt!=CVI_FMT_FP32 || t->shape.dim_size!=4 ||
      t->shape.dim[0]!=1 || t->shape.dim[1]!=channels ||
      t->shape.dim[2]!=height+pad || t->shape.dim[3]!=width ||
      CVI_NN_TensorSize(t)!=channels*plane*sizeof(float) || !CVI_NN_TensorPtr(t))
    throw std::runtime_error("US3Net requires NCHW FP32 320x208 model I/O");
}
}

struct US3Net::Network {
  CVI_MODEL_HANDLE handle=nullptr;
  CVI_TENSOR *inputs=nullptr,*outputs=nullptr,*views[2]{};
  float lut[3][256];
  ~Network() { if (handle) CVI_NN_CleanupModel(handle); }
  void load(const std::string& path) {
    if (CVI_NN_RegisterModel(path.c_str(),&handle))
      throw std::runtime_error("Cannot load US3Net cvimodel: "+path);
    int32_t ni=0,no=0;
    if (CVI_NN_GetInputOutputTensors(handle,&inputs,&ni,&outputs,&no) || ni!=2 || no!=1)
      throw std::runtime_error("Expected two US3Net inputs and one disparity output");
    for (int i=0;i<2;i++) {
      views[i]=CVI_NN_GetTensorByName(i?"right":"left",inputs,ni);
      checkTensor(views[i],3);
    }
    checkTensor(outputs,1);
    if (std::strcmp(CVI_NN_TensorName(outputs),"disparity_Add_f32"))
      throw std::runtime_error("Unexpected US3Net disparity tensor");
    const float mean[]={.485f,.456f,.406f},sd[]={.229f,.224f,.225f};
    for (int c=0;c<3;c++) for (int i=0;i<256;i++) lut[c][i]=(i/255.f-mean[c])/sd[c];
  }
  void encode(int side,const cv::Mat& image) {
    if (image.type()!=CV_8UC1 || image.cols!=width || image.rows!=height)
      throw std::runtime_error("Expected a rectified 320x200 mono8 image");
    float* dst=static_cast<float*>(CVI_NN_TensorPtr(views[side]));
    for (int c=0;c<3;c++,dst+=plane) {
      // Padding follows normalization, so it is zero in network space.
      std::fill_n(dst,width*pad,0.f);
      for (int y=0;y<height;y++) {
        auto src=image.ptr<uint8_t>(y);
        auto row=dst+width*(pad+y);
        for (int x=0;x<width;x++) row[x]=lut[c][src[x]];
      }
    }
  }
};

US3Net::US3Net(const std::string& calibration,const std::string& model)
    : geometry_(calibration,width,0,true),net_(new Network) {
  net_->load(model);
}
US3Net::~US3Net()=default;

cv::Mat US3Net::compute(const cv::Mat& left,const cv::Mat& right,PipelineTiming& timing) {
  double cpu=ms(CLOCK_THREAD_CPUTIME_ID),start=ms();
  if (left.type()!=CV_8UC1 || right.type()!=CV_8UC1 || left.size()!=cv::Size(640,400) || right.size()!=left.size())
    throw std::runtime_error("Expected synchronized 640x400 mono8 images");
  cv::resize(left,reduced_[0],cv::Size(width,height),0,0,cv::INTER_AREA);
  cv::resize(right,reduced_[1],cv::Size(width,height),0,0,cv::INTER_AREA);
  // A duplicated stream or a blank sensor can still produce plausible disparities.
  if (constantImage(reduced_[0]) || constantImage(reduced_[1]) ||
      cv::norm(reduced_[0],reduced_[1],cv::NORM_INF)==0) {
    timing.downsample=ms()-start;
    timing.cpu=ms(CLOCK_THREAD_CPUTIME_ID)-cpu;
    return cv::Mat::zeros(height,width,CV_16U);
  }
  double reduced=ms();
  auto rect=geometry_.rectify(reduced_[0],reduced_[1]);
  timing.downsample=reduced-start;
  timing.rectify=ms()-reduced;
  int ref=geometry_.intrinsics().reference;
  auto result=infer(rect[ref],rect[1-ref],timing);
  timing.cpu=ms(CLOCK_THREAD_CPUTIME_ID)-cpu;
  return result;
}

cv::Mat US3Net::infer(const cv::Mat& reference,const cv::Mat& target,PipelineTiming& timing) {
  double start=ms();
  if (cv::norm(reference,target,cv::NORM_INF)==0)
    return cv::Mat::zeros(height,width,CV_16U);
  net_->encode(0,reference);
  net_->encode(1,target);
  double encoded=ms();
  if (CVI_NN_Forward(net_->handle,net_->inputs,2,net_->outputs,1))
    throw std::runtime_error("US3Net TPU forward failed");
  double predicted=ms();
  const auto& k=geometry_.intrinsics();
  const auto disp=static_cast<const float*>(CVI_NN_TensorPtr(net_->outputs))+width*pad;
  const double scale=1000*k.fx*k.baseline;
  cv::Mat depth=cv::Mat::zeros(height,width,CV_16U);
  for (int y=0;y<height;y++) {
    auto a=geometry_.valid(k.reference).ptr<uint8_t>(y);
    auto b=geometry_.valid(1-k.reference).ptr<uint8_t>(y);
    auto out=depth.ptr<uint16_t>(y);
    for (int x=0;x<width;x++) {
      float d=disp[y*width+x];
      if (!a[x] || !(d>0 && d<=x)) continue;
      double u=x-double(d);
      if (!b[int(u)] || !b[int(std::ceil(u))]) continue;
      double z=scale/d;
      if (z>=1 && z<=65535) out[x]=uint16_t(std::lround(z));
    }
  }
  timing.prefilter=encoded-start;
  timing.match=predicted-encoded;
  timing.filter=ms()-predicted;
  return depth;
}
