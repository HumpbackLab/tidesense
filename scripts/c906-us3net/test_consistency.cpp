// SPDX-License-Identifier: GPL-3.0-or-later
// Board-only check of the complete mono8 stereo pair -> millimetres path.
#include "cpu_offload.hpp"
#include "us3net.hpp"
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
struct Sample {
  std::string name;
  cv::Mat left, right;
  bool reject = false;
};

std::vector<Sample> samples(int reference) {
  // Same seed, shifts and opposite camera orientation as test_us3net.cpp.
  // With real optics a raw shift is a stimulus, not a metric ground truth.
  cv::Mat texture(400,640,CV_8U), noise(400,640,CV_8U);
  cv::RNG random(502);
  random.fill(texture,cv::RNG::UNIFORM,0,256);
  std::vector<Sample> inputs;
  for (int d : {4,8,16,24,32,48,64,0}) {
    cv::Mat shifted=cv::Mat::zeros(texture.size(),CV_8U), right;
    texture.colRange(2*d,640).copyTo(shifted.colRange(0,640-2*d));
    cv::flip(reference ? texture : shifted,right,-1);
    inputs.push_back({"shift_"+std::to_string(d),reference ? shifted : texture,right});
  }
  random.fill(noise,cv::RNG::UNIFORM,0,256);
  inputs.push_back({"noise",texture,noise});
  const cv::Mat blank=cv::Mat::zeros(texture.size(),CV_8U);
  cv::Mat edge=blank.clone(), other=blank.clone();
  edge.colRange(0,319).setTo(255);
  other.colRange(302,640).setTo(255);
  inputs.push_back({"edge",edge,other});
  inputs.push_back({"duplicate",texture,texture,true});
  inputs.push_back({"blank_left",blank,noise,true});
  inputs.push_back({"blank_right",texture,blank,true});
  inputs.push_back({"blank_both",blank,blank,true});
  return inputs;
}

struct Release {
  ~Release() { cvi::runtime::releaseOffload(); }
};

bool run(const char* calibration,const char* model,bool offload,std::vector<cv::Mat>& baseline) {
  if (setenv("TIDESENSE_C906_US3NET",offload ? "1" : "0",1))
    throw std::runtime_error("setenv failed");
  Release release;  // Destroy the model before releasing the thread-local session.
  US3Net net(calibration,model);
  const auto& k=net.geometry().intrinsics();
  const auto inputs=samples(k.reference);
  const char* path=offload ? "C906" : "A53";
  const bool record=baseline.empty();
  std::cout<<"path="<<path<<" reference="<<k.reference<<" fx="<<k.fx
           <<" baseline_m="<<k.baseline<<std::endl;
  PipelineTiming warmup;
  net.compute(inputs.front().left,inputs.front().right,warmup);
  if (cvi::runtime::offloadActive()!=offload)
    throw std::runtime_error("Wrong offload state after warmup. Check C906 firmware and mailbox.");
  double wall=0;
  PipelineTiming sum;
  int forwards=0,valid_total=0,mismatches=0;
  using Clock=std::chrono::steady_clock;
  for (size_t i=0;i<inputs.size();++i) {
    const auto& input=inputs[i];
    PipelineTiming timing;
    const auto start=Clock::now();
    cv::Mat depth=net.compute(input.left,input.right,timing);
    const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    if (cvi::runtime::offloadActive()!=offload)
      throw std::runtime_error(input.name+": wrong offload state");
    if (depth.type()!=CV_16UC1 || depth.size()!=cv::Size(320,200))
      throw std::runtime_error(input.name+": invalid depth format");
    const int valid=cv::countNonZero(depth);
    if (input.reject && (valid || timing.match>0))
      throw std::runtime_error(input.name+": expected rejection before TPU forward");
    if (timing.match>0) {
      wall+=ms;
      sum.cpu+=timing.cpu;
      sum.downsample_cpu+=timing.downsample_cpu;
      sum.rectify_cpu+=timing.rectify_cpu;
      sum.encode_cpu+=timing.encode_cpu;
      sum.forward_cpu+=timing.forward_cpu;
      sum.convert_cpu+=timing.convert_cpu;
      ++forwards;
    } else if (!input.reject && input.name!="shift_0") {
      throw std::runtime_error(input.name+": expected a TPU forward");
    }
    valid_total+=valid;
    std::cout<<"path="<<path<<" input="<<input.name<<" valid="<<valid;
    if (!record) {
      const auto& expected=baseline.at(i);
      const int diff=cv::countNonZero(depth!=expected);
      std::cout<<" mismatches="<<diff<<" max_mm="<<cv::norm(depth,expected,cv::NORM_INF);
      mismatches+=diff;
    } else {
      baseline.push_back(depth.clone());
    }
    std::cout<<'\n';
  }
  if (!forwards || !valid_total) throw std::runtime_error("No valid inference results");
  std::cout<<"path="<<path<<" offload="<<cvi::runtime::offloadActive()
           <<" image_io="<<cvi::runtime::imageOffloadActive()
           <<" tdma="<<cvi::runtime::tensorDmaActive()
           <<" forwards="<<forwards<<" mean_wall_ms="<<wall/forwards<<" mean_cpu_ms="<<sum.cpu/forwards
           <<" downsample_cpu_ms="<<sum.downsample_cpu/forwards
           <<" rectify_cpu_ms="<<sum.rectify_cpu/forwards
           <<" encode_cpu_ms="<<sum.encode_cpu/forwards
           <<" forward_cpu_ms="<<sum.forward_cpu/forwards
           <<" convert_cpu_ms="<<sum.convert_cpu/forwards
           <<" valid="<<valid_total;
  if (!record) std::cout<<" pixels="<<inputs.size()*320*200<<" mismatches="<<mismatches;
  std::cout<<std::endl;
  return mismatches==0;
}
} // namespace

int main(int argc,char** argv) try {
  if (argc!=3) throw std::runtime_error("usage: us3net_consistency calibration.yaml us3net.cvimodel");
  cv::setNumThreads(1);
  std::cout<<std::fixed<<std::setprecision(4);
  std::vector<cv::Mat> baseline;
  bool ok=true;
  for (int round=1;round<=2;++round) {
    std::cout<<"round="<<round<<std::endl;
    for (bool offload : {false,true}) {
      if (!run(argv[1],argv[2],offload,baseline)) ok=false;
      if (cvi::runtime::offloadActive()) throw std::runtime_error("Session still active after teardown");
    }
  }
  std::cout<<"US3Net consistency "<<(ok?"PASS":"FAIL")<<std::endl;
  return ok ? 0 : 1;
} catch (const std::exception& e) {
  std::cerr<<e.what()<<'\n';
  return 2;
}
