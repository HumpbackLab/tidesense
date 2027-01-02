// SPDX-License-Identifier: GPL-3.0-or-later
#include "near_depth.hpp"
#include <opencv2/imgproc.hpp>
#include <cmath>

NearPair NearDepth::reduce(const cv::Mat& reference,const cv::Mat& target) {
  NearPair images;
  cv::resize(reference,images[0],cv::Size(),.5,.5,cv::INTER_AREA);
  cv::resize(target,images[1],cv::Size(),.5,.5,cv::INTER_AREA);
  return images;
}

NearDepth::NearDepth(const StereoDepth& geometry) {
  const auto& k=geometry.intrinsics();
  scale_=k.fx*k.baseline*8000.; // half focal length, Q4 pixels, millimetres
  auto masks=reduce(geometry.valid(k.reference),geometry.valid(1-k.reference));
  for (int i=0;i<2;++i) {
    // Require a complete 2x2 block and allow for the larger matching footprint.
    cv::erode(masks[i],valid_[i],cv::Mat::ones(3,3,CV_8U));
  }
  matcher_=cv::StereoBM::create(32,9);
  matcher_->setPreFilterType(cv::StereoBM::PREFILTER_XSOBEL);
  matcher_->setTextureThreshold(30);
  matcher_->setUniquenessRatio(20);
  matcher_->setSpeckleWindowSize(30);
  matcher_->setSpeckleRange(2);
}

void NearDepth::merge(const NearPair& pair,cv::Mat depth) {
  CV_Assert(depth.type()==CV_16UC1 && pair[0].size()==valid_[0].size() &&
            pair[1].size()==pair[0].size() && depth.cols==2*pair[0].cols && depth.rows==2*pair[0].rows);
  matcher_->compute(pair[0],pair[1],forward_);
  // Do not let a single ambiguous close match overwrite the main depth.
  // Match back from the target with positive disparities in mirrored images.
  cv::flip(pair[1],flipped_[0],1);
  cv::flip(pair[0],flipped_[1],1);
  matcher_->compute(flipped_[0],flipped_[1],reverse_);
  for (int y=0;y<forward_.rows;++y) {
    auto f=forward_.ptr<int16_t>(y),r=reverse_.ptr<int16_t>(y);
    auto a=valid_[0].ptr<uint8_t>(y),b=valid_[1].ptr<uint8_t>(y);
    auto top=depth.ptr<uint16_t>(2*y),bottom=depth.ptr<uint16_t>(2*y+1);
    for (int x=31;x<forward_.cols;++x) {
      int d=f[x];
      // Primary D32 covers disparities up to ~30 pixels. Keep a short
      // overlap at the boundary and reject the clipped D32 endpoint.
      if (d<14*16 || d>30*16+8 || a[x]!=255) continue;
      if (b[x-(d>>4)]!=255 || b[x-((d+15)>>4)]!=255) continue;
      int back=r[forward_.cols-1-x+((d+8)>>4)];
      if (back>30*16+8 || std::abs(d-back)>12) continue;
      long mm=std::lround(scale_/d);
      if (mm<1 || mm>65535) continue;
      for (int i=2*x;i<=2*x+1;++i) {
        if (!top[i] || d>15*16) top[i]=uint16_t(mm);
        if (!bottom[i] || d>15*16) bottom[i]=uint16_t(mm);
      }
    }
  }
}
