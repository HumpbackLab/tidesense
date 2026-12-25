// SPDX-License-Identifier: GPL-3.0-or-later
#include "host.hpp"
#include <opencv2/imgproc.hpp>
#include "sgm_reference.hpp"
#include <cstdlib>
#include "live_camera.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

using Clock=std::chrono::steady_clock;
static void require(bool ok,const char* message) {
  if (!ok) throw std::runtime_error(message);
}

static void synthetic(int n,cv::Mat& left,cv::Mat& right) {
  // Keep the original six-case seeds and add two low-contrast cases.
  const int kind=n%8;
  cv::RNG rng(kind<6 ? 912+(n/8)*6+kind : 2312+n);
  rng.fill(left,cv::RNG::UNIFORM,0,256);
  int shift=16;
  switch (kind) {
    case 1: left.setTo(0); break;
    case 2:
      for (int x=16;x<640;x+=16) left.colRange(0,16).copyTo(left.colRange(x,x+16));
      shift=0;
      break;
    case 3: shift=4;break;
    case 4: shift=58;break;
    case 5: rng.fill(right,cv::RNG::UNIFORM,0,256);return;
    case 6: rng.fill(left,cv::RNG::UNIFORM,120,137);break;
    case 7:
      rng.fill(left,cv::RNG::UNIFORM,120,137);
      rng.fill(right,cv::RNG::UNIFORM,120,137);
      return;
  }
  cv::Mat upright=cv::Mat::zeros(left.size(),CV_8U);
  left.colRange(0,640-shift).copyTo(upright.colRange(shift,640));
  if (kind==6) {
    cv::Mat noise(left.size(),CV_16S);
    rng.fill(noise,cv::RNG::NORMAL,0,6);
    cv::add(upright,noise,upright,cv::noArray(),CV_8U);
  }
  cv::flip(upright,right,-1);
}

int main(int argc,char** argv) try {
  require(argc==5 || argc==6,
          "capture HELPER SENSOR.ini PAIRS | reference|compare CALIBRATION RESULT FRAMES [PAIRS]");
  cv::setNumThreads(1);
  std::string mode=argv[1];
  if (mode=="capture") {
    std::ofstream out(argv[4],std::ios::binary);
    LiveCamera camera(argv[2],argv[3]);
    volatile sig_atomic_t stop=0;
    for(int n=0;n<24;n++) {
      LivePair pair;
      require(camera.next(pair,stop),"Camera stopped");
      if (n>=12) for (auto im:{pair.left,pair.right})
        out.write(reinterpret_cast<char*>(im.data),640*400);
    }
    out.close();
    require(out.good() && camera.stop()==0,"Capture failed");
    return 0;
  }
  const char *matcher=std::getenv("C906_DEPTH_MATCHER");
  bool sgm=matcher && std::string(matcher)=="sgm";
  bool compare=mode=="compare";
  require(compare || mode=="reference","Unknown mode");
  int count=std::stoi(argv[4]);
  require(count>0 && count<=10000,"Invalid count");
  std::fstream file(argv[3],std::ios::binary|(compare?std::ios::in:std::ios::out));
  require(file.good(),"Cannot open reference");
  std::ifstream pairs;
  if (argc==6) pairs.open(argv[5],std::ios::binary);
  std::unique_ptr<C906Depth> remote;
  std::unique_ptr<DepthPipeline> local;
  if (compare) remote.reset(new C906Depth(argv[2]));
  else local.reset(new DepthPipeline(argv[2]));
  cv::Mat left(400,640,CV_8U),right(400,640,CV_8U),expected(200,320,CV_16U);
  std::vector<double> times;
  int errors=0,valid=0;
  int ground_truth=0,outliers=0,unrelated=0;
  int noisy_valid=0,noisy_bad=0,weak_unrelated=0;
  double cpu=0,wall=0,stages[5]={};
  for (int n=0;n<count;n++) {
    if (argc==6) {
      for (auto im:{left,right}) pairs.read(reinterpret_cast<char*>(im.data),640*400);
      require(pairs.good(),"Truncated input");
    } else synthetic(n,left,right);
    PipelineTiming t;
    auto begin=Clock::now();
    cv::Mat z;
    if (compare) z=remote->compute(left,right,t);
    else if (!sgm) z=local->compute(left,right,t);
    else {
      auto filtered=local->prepare(left,right,t);
      auto result=local->match(filtered,t);
      supportMatches(filtered,result);
      z=local->finish(result,filtered[0],t);
    }
    double elapsed=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
    wall+=elapsed;cpu+=t.cpu;times.push_back(elapsed);
    stages[0]+=t.downsample;stages[1]+=t.rectify;stages[2]+=t.prefilter;
    stages[3]+=t.match;stages[4]+=t.filter;
    int pixels=cv::countNonZero(z);
    valid+=pixels;
    if (argc==5 && n%8==0) {
      auto center=z(cv::Rect(80,40,190,120));
      require(cv::countNonZero((center>950)&(center<1050))>20000,"1m plane lost");
    }
    if (argc==5 && (n%8==1 || n%8==2)) require(!pixels,"Flat or periodic accepted");
    if (argc==5) {
      if (n%8==7) weak_unrelated+=pixels;
      else if (n%8==6) {
        noisy_valid+=pixels;
        noisy_bad+=cv::countNonZero((z>0)&((z<900)|(z>1100)));
      }
      else if (n%8==5) unrelated+=pixels;
      else if (n%8!=1 && n%8!=2) {
        const double mm=n%8==3 ? 4000. : n%8==4 ? 8000./29 : 1000.;
        ground_truth+=pixels;
        outliers+=cv::countNonZero((z>0)&((z<mm*.9)|(z>mm*1.1)));
      }
    }
    if (compare) {
      file.read(reinterpret_cast<char*>(expected.data),128000);
      int mismatch=cv::countNonZero(expected!=z);
      if (mismatch && !errors) {
        std::vector<cv::Point> bad;
        cv::findNonZero(expected!=z,bad);
        std::cerr<<"frame "<<n<<" mismatches="<<mismatch<<" bounds="<<cv::boundingRect(bad)
                 <<" first="<<bad.front()<<" expected="<<expected.at<uint16_t>(bad.front())
                 <<" got="<<z.at<uint16_t>(bad.front())<<std::endl;
      }
      errors+=mismatch;
    } else file.write(reinterpret_cast<char*>(z.data),128000);
    require(file.good(),"Reference I/O failed");
  }
  if (compare) require(file.peek()==EOF,"Reference length mismatch");
  else {
    file.close();
    require(file.good(),"Failed to save reference");
  }
  std::sort(times.begin(),times.end());
  std::cout<<mode<<" frames="<<count<<" valid="<<valid<<" errors="<<errors<<" wall_ms="<<wall/count
           <<" p95_ms="<<times[(95*count-1)/100]<<" thread_cpu_ms="<<cpu/count<<" stages_ms=";
  for (auto v:stages) std::cout<<v/count<<" ";
  if (argc==5) std::cout<<"planes_valid="<<ground_truth<<" outliers_10pct="<<outliers
                       <<" unrelated_valid="<<unrelated<<" noisy_valid="<<noisy_valid
                       <<" noisy_bad="<<noisy_bad<<" weak_unrelated="<<weak_unrelated;
  std::cout<<std::endl;
  if (argc==5 && count==80) {
    require(!outliers && !noisy_bad,"Plane depth outliers above 10 percent");
    require(!weak_unrelated && unrelated<=580,"False matches on unrelated images increased");
    require(noisy_valid>=476392 && (!sgm || noisy_valid>476392),
            "Noisy-plane coverage regressed against SAD");
  }
  return errors?1:0;
} catch(const std::exception& e) { std::cerr<<e.what()<<std::endl;return 1; }
