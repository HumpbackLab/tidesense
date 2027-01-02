// SPDX-License-Identifier: GPL-3.0-or-later
#include "us3net.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

// Run on the TPU with the synthetic, opposite-orientation calibration.
int main(int argc,char** argv) try {
  if (argc!=3) throw std::runtime_error("usage: us3net_test plane.yaml us3net.cvimodel");
  cv::setNumThreads(1);
  US3Net net(argv[1],argv[2]);
  const auto& k=net.geometry().intrinsics();
  if (k.reference!=1 || std::abs(k.baseline-.05)>1e-5)
    throw std::runtime_error("Expected the 50 mm synthetic test rig");
  cv::Mat texture(400,640,CV_8U);
  cv::RNG random(502);
  random.fill(texture,cv::RNG::UNIFORM,0,256);
  cv::Mat right;
  cv::flip(texture,right,-1);
  bool ok=true;
  for (int d : {4,8,16,24,32,48,64,0}) {
    cv::Mat left=cv::Mat::zeros(texture.size(),CV_8U);
    texture.colRange(2*d,640).copyTo(left.colRange(0,640-2*d));
    PipelineTiming timing;
    auto depth=net.compute(left,right,timing);
    std::vector<int> values;
    for (int y=48;y<152;++y) for (int x=96;x<272;++x) {
      auto z=depth.at<uint16_t>(y,x);
      if (z) values.push_back(z);
    }
    std::sort(values.begin(),values.end());
    double expected=d ? k.fx*k.baseline*1000/d : 0;
    int median=values.empty()?0:values[values.size()/2];
    double fill=values.size()/double(104*176);
    std::cout<<"shift_px="<<d<<" expected_mm="<<expected<<" median_mm="<<median
             <<" valid="<<fill<<" forward_ms="<<timing.match<<std::endl;
    if (d && (fill<.85 || std::abs(expected-median)>.15*expected)) ok=false;
    if (!d && cv::countNonZero(depth)) ok=false;
  }
  PipelineTiming timing;
  if (cv::countNonZero(net.compute(texture,texture,timing)) ||
      cv::countNonZero(net.compute(cv::Mat::zeros(texture.size(),CV_8U),right,timing)))
    throw std::runtime_error("Duplicate or missing sensor generated depth");
  return ok ? 0 : 1;
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n';return 2; }
