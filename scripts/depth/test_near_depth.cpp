// SPDX-License-Identifier: GPL-3.0-or-later
#include "near_depth.hpp"
#include <iostream>
#include <stdexcept>
#include <cmath>

static void check(bool ok,const char* what) {
  if (!ok) throw std::runtime_error(what);
}
int main(int argc,char** argv) try {
  if (argc!=2) return 2;
  StereoDepth plane(argv[1],320,32,true);
  auto k=plane.intrinsics();
  // 160 px focal length and 50 mm baseline, rectified in matching order.
  NearDepth near_depth(plane);
  cv::RNG rng(83);
  cv::Mat left(200,320,CV_8U),right(left.size(),CV_8U);
  rng.fill(left,cv::RNG::UNIFORM,0,256);
  for (int shift : {8,28,32,40,50,54,60,70}) {
    rng.fill(right,cv::RNG::UNIFORM,0,256);
    left.colRange(shift,320).copyTo(right.colRange(0,320-shift));
    cv::Mat out=cv::Mat::zeros(left.size(),CV_16U);
    auto pair=NearDepth::reduce(left,right);
    near_depth.merge(pair,out);
    int hits=cv::countNonZero(out);
    if (shift==8 || shift==70) {
      check(!hits,"far or out-of-range false positive");
      continue;
    }
    auto expected=int(std::lround(1000*k.fx*k.baseline/shift));
    cv::Mat good;
    cv::inRange(out,cv::Scalar(expected-5),cv::Scalar(expected+5),good);
    std::cout<<"plane "<<expected<<" mm: "<<cv::countNonZero(good)<<"/"<<hits<<" within 5 mm\n";
    check(hits>15000 && cv::countNonZero(good)>=hits*.99,"near depth or coverage");
  }
  left.setTo(127);right.setTo(127);
  cv::Mat background(left.size(),CV_16U,cv::Scalar(1000));
  near_depth.merge(NearDepth::reduce(left,right),background);
  check(!cv::countNonZero(background!=1000),"untextured pair altered depth");
  return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
