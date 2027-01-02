// SPDX-License-Identifier: GPL-3.0-or-later
#include "us3net.hpp"
#include "us3net_io.hpp"
#include <cviruntime.h>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <time.h>

namespace {
using namespace us3;
double ms(clockid_t clock=CLOCK_MONOTONIC) {
  timespec ts{};
  if (clock_gettime(clock,&ts)) throw std::runtime_error("clock_gettime");
  return ts.tv_sec*1000.0+ts.tv_nsec*1e-6;
}
bool constantImage(const cv::Mat& image) {
  // Downsampled images are flat mono8 buffers. Most real frames differ
  // within the first few bytes, so avoid scanning the whole image.
  if (image.isContinuous()) return std::memcmp(image.data,image.data+1,image.total()-1)==0;
  double min,max;
  cv::minMaxLoc(image,&min,&max);
  return min==max;
}
bool identical(const cv::Mat& a,const cv::Mat& b) {
  if (a.isContinuous() && b.isContinuous()) return std::memcmp(a.data,b.data,a.total())==0;
  return cv::norm(a,b,cv::NORM_INF)==0;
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
  Encoder encoder;
  DepthTable depths;
  explicit Network(const DepthIntrinsics& k):depths(1000*k.fx*k.baseline) {}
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
  }
  void encode(int side,const cv::Mat& image) {
    if (image.type()!=CV_8UC1 || image.cols!=width || image.rows!=height)
      throw std::runtime_error("Expected a rectified 320x200 mono8 image");
    float* dst=static_cast<float*>(CVI_NN_TensorPtr(views[side]));
    encoder.encode(image.data,image.step,dst);
  }
};

US3Net::US3Net(const std::string& calibration,const std::string& model)
    : geometry_(calibration,width,0,true),net_(new Network(geometry_.intrinsics())) {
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
      identical(reduced_[0],reduced_[1])) {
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
  if (identical(reference,target))
    return cv::Mat::zeros(height,width,CV_16U);
  net_->encode(0,reference);
  net_->encode(1,target);
  double encoded=ms();
  if (CVI_NN_Forward(net_->handle,net_->inputs,2,net_->outputs,1))
    throw std::runtime_error("US3Net TPU forward failed");
  double predicted=ms();
  const auto& k=geometry_.intrinsics();
  const auto disp=static_cast<const float*>(CVI_NN_TensorPtr(net_->outputs))+width*pad;
  cv::Mat depth(height,width,CV_16U);
  for (int y=0;y<height;y++) {
    net_->depths.convert(disp+y*width,geometry_.valid(k.reference).ptr<uint8_t>(y),
                          geometry_.valid(1-k.reference).ptr<uint8_t>(y),depth.ptr<uint16_t>(y));
  }
  timing.prefilter=encoded-start;
  timing.match=predicted-encoded;
  timing.filter=ms()-predicted;
  return depth;
}
