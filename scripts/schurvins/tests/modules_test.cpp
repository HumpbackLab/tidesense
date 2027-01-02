// SPDX-License-Identifier: GPL-3.0-or-later
// Host fixture. Replace only the board TPU and ROS endpoints.
#include "modules/depth_data.hpp"
#include "depth_ros.hpp"
#include <fstream>
#include "modules/latest.hpp"
#include "us3net.hpp"
#include "../../c906-us3net/cpu_offload.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <time.h>
#include <unistd.h>
using namespace tide;
namespace {
void check(bool v, const char* why) {
  if (!v) throw std::runtime_error(why);
}
template<class F> void waitFor(F f) {
  for (int i=0;i<500;++i) {
    if (f()) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  throw std::runtime_error("module timed out");
}
std::atomic<int> models{0};
std::atomic<bool> held{false}, fail_load{false}, fail_forward{false}, entered{false};
std::atomic<uint64_t> submitted{0};
struct Sink final : Module {
  std::mutex mutex;
  std::vector<DepthData> frames;
  void onDepth(const DepthData& data) noexcept override {
    std::lock_guard<std::mutex> guard(mutex);
    frames.push_back(data);
  }
  size_t count() {
    std::lock_guard<std::mutex> guard(mutex);
    return frames.size();
  }
};
int ctl(std::string cmd, std::string arg = {}) {
  std::string name = "test", flag = "--depth-ctl";
  char* argv[]={&name[0], &flag[0], &cmd[0], &arg[0]};
  return depthControl(arg.empty()?3:4, argv);
}
void sendFrame(ModuleManager& modules, int id, bool tracking) {
  FrameData f;
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  f.info.capture_ns = uint64_t(ts.tv_sec)*1000000000ULL + ts.tv_nsec;
  f.info.sequence = id;
  f.info.stamp_ns = 2000000000ULL + id*100000000ULL;
  f.info.ros_ns = f.info.stamp_ns + 5000;
  f.info.pose.valid = tracking;
  f.info.pose.p[0] = id;
  f.left = cv::Mat(1, 1, CV_8U, cv::Scalar(id));
  f.right = cv::Mat(1, 1, CV_8U, cv::Scalar(2));
  modules.onFrame(f);
}
}

bool cvi::runtime::offloadActive() noexcept { return false; }
bool cvi::runtime::imageOffloadActive() noexcept { return false; }
bool cvi::runtime::tensorDmaActive() noexcept { return false; }
void cvi::runtime::releaseOffload() noexcept { if (models) std::abort(); }
struct US3Net::Network {};
StereoDepth::StereoDepth(const std::string&, int, int, bool) {
  info_.width = 320;
  info_.height = 200;
}
US3Net::US3Net(const std::string& path, const std::string&) : geometry_(path,320,0,true) {
  check(!fail_load, "injected load failure");
  ++models;
}
US3Net::~US3Net() { --models; }
cv::Mat US3Net::compute(const cv::Mat& l, const cv::Mat& r, PipelineTiming&) {
  entered = true;
  waitFor([]{ return !held; });
  check(!fail_forward, "injected inference failure");
  return cv::Mat(200,320,CV_16UC1,cv::Scalar(l.at<uint8_t>(0,0)*r.at<uint8_t>(0,0)));
}
struct DepthRos::Impl {};
DepthRos::DepthRos(const DepthIntrinsics&) {}
DepthRos::~DepthRos() = default;
bool DepthRos::submit(uint64_t stamp, const cv::Mat&, const VisualPose& pose, const NearPair&) {
  check(!pose.valid, "duplicate pose");
  submitted = stamp;
  return true;
}

int main() try {
  Latest<int> latest;
  int out;
  check(!latest.submit(1,1), "disabled");
  for (int hz: {1,5,10,15,20}) {
    latest.configure(hz);
    int count=0;
    for (int i=0;i<200;i++) {
      latest.submit(1000000000ULL+50000000ULL*i, i);
      if (latest.take(out)) {
        ++count;
        check(out==i,"mailbox latency");
      }
    }
    check(count==10*hz,"rate");
  }
  latest.configure(20);
  check(latest.submit(1,1) && !latest.submit(50000001,2),"coalesced wakeup");
  check(latest.overwritten==1 && latest.take(out) && out==2,"latest-only delivery");
  const char* path=std::getenv("SCHUR_DEPTH_SOCKET");
  check(path && *path && access(path,F_OK),"test socket");
  {
    ModuleManager modules;
    auto* sink = new Sink;
    modules.add(std::unique_ptr<Module>(sink));
    const std::string model = std::string(path) + ".model";
    modules.add(depthModule({"test",640,400}, modules, model));
    waitFor([&]{return !access(path,F_OK);});
    check(!ctl("status") && !models,"idle");
    check(ctl("start") && !models, "missing model");
    std::ofstream(model) << "dummy";
    fail_load = true;
    check(ctl("start") && !models,"load error");
    fail_load = false;
    check(!ctl("start","20") && models==1,"enable");
    check(ctl("start","21") && models==1,"invalid rate");
    held = true;
    sendFrame(modules, 1, true);
    waitFor([]{return entered.load();});
    sendFrame(modules, 2, true);
    sendFrame(modules, 3, false);
    held = false;
    waitFor([&]{return sink->count()==2;});
    check(!ctl("stop") && !models, "unload");
    const auto& a=sink->frames[0];
    const auto& b=sink->frames[1];
    check(a.info.pose.valid && a.info.pose.p[0]==1 && a.mm.at<uint16_t>(0,0)==2,"same-frame pose");
    check(!b.info.pose.valid && b.info.sequence==3 && b.mm.at<uint16_t>(0,0)==6 &&
          b.info.ros_ns==submitted && b.camera.width==320,"tracking lost");
    check(!ctl("start"),"restart");
    fail_forward = true;
    sendFrame(modules, 4, true);
    waitFor([]{return !models;});
    check(ctl("status") && sink->count()==2,"inference error");
    fail_forward = false;
    check(!ctl("start","15"),"recover");
    sendFrame(modules, 5, true);
    waitFor([&]{return sink->count()==3;});
  }
  check(access(path,F_OK) && !models,"cleanup");
  std::cout << "MODULES PASS\n";
  return 0;
} catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
