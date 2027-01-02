// SPDX-License-Identifier: GPL-3.0-or-later
#include "depth_data.hpp"
#include "depth_ros.hpp"
#include "control.hpp"
#include "latest.hpp"
#include "us3net.hpp"
#include "../../c906-us3net/cpu_offload.hpp"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

namespace tide {
namespace {
uint64_t monotonicNs() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return uint64_t(ts.tv_sec) * 1000000000ULL + ts.tv_nsec;
}
unsigned rate(const std::string& s) {
  unsigned value = 0;
  if (!s.empty() && s.size() <= 2 && s.find_first_not_of("0123456789") == std::string::npos)
    value = unsigned(std::stoul(s));
  if (value < 1 || value > 20) throw std::runtime_error("Depth frequency must be 1..20");
  return value;
}
std::string setting(const char* name, const char* fallback) {
  const auto* s = std::getenv(name);
  return s ? s : fallback;
}

struct Stats {
  uint64_t completed = 0, queued = 0, first = 0, last = 0;
  double cpu_ms = 0, latency_ms = 0;
};

class DepthModule final : public Module {
 public:
  DepthModule(const ModuleContext& config, ModuleManager& modules, const std::string& model)
      : config_(config), modules_(modules), model_(model) {
    wake_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wake_ < 0) throw std::runtime_error("Cannot create depth eventfd");
    try { worker_ = std::thread(&DepthModule::run, this); }
    catch (...) { close(wake_); throw; }
  }
  ~DepthModule() override {
    stop();
    close(wake_);
  }
  void stop() noexcept override {
    if (!worker_.joinable()) return;
    stopping_ = true;
    wake();
    worker_.join();
  }
  void onFrame(const FrameData& frame) noexcept override {
    if (latest_.submit(frame.info.stamp_ns, frame)) wake();
  }

 private:
  const ModuleContext config_;
  ModuleManager& modules_;
  const std::string model_;
  Latest<FrameData> latest_;
  int wake_;
  std::atomic<bool> stopping_{false};
  std::thread worker_;

  // Control, model lifetime, inference and stats are all confined to the
  // worker. No loading, unloading, IPC waits or network work on VIO.
  std::unique_ptr<US3Net> net_;
  std::unique_ptr<DepthRos> ros_;
  unsigned hz_ = 0;
  Stats stats_;
  std::string error_;
  std::ofstream profile_;

  void wake() noexcept {
    while (eventfd_write(wake_, 1) && errno == EINTR) {}
  }
  std::string status() const {
    const auto& s = stats_;
    const double n = double(s.completed ? s.completed : 1);
    std::ostringstream out;
    out << "state=" << (!error_.empty() ? "error" : (net_ ? "running" : "stopped"))
        << " c906=" << cvi::runtime::offloadActive()
        << " image_io=" << cvi::runtime::imageOffloadActive() << " tdma=" << cvi::runtime::tensorDmaActive()
        << " hz=" << hz_ << " completed=" << s.completed << " queued=" << s.queued
        << " overwritten=" << latest_.overwritten.load() << " busy=" << latest_.busy.load()
        << std::fixed << std::setprecision(3)
        << " cpu_ms=" << s.cpu_ms/n << " latency_ms=" << s.latency_ms/n
        << " actual_hz=" << (s.last > s.first ? (n - 1)*1e9/(s.last - s.first) : 0);
    if (!error_.empty()) out << " error=" << error_;
    return out.str();
  }
  void disable(const std::string& error = {}) {
    if (net_) std::cerr << "depth: " << status() << '\n';
    latest_.configure(0);
    hz_ = 0;
    ros_.reset();
    net_.reset();
    cvi::runtime::releaseOffload();
    if (profile_.is_open()) profile_.flush();
    error_ = error.substr(0, error.find_first_of("\r\n"));
    if (!error_.empty()) std::cerr << "depth: " << error_ << '\n';
  }
  void enable(unsigned hz) {
    if (hz_ == hz && net_) return;
    if (!net_) {
      if (config_.width != 640 || config_.height != 400)
        throw std::runtime_error("US3Net requires 640x400 stereo input");
      if (std::ifstream(model_, std::ios::binary | std::ios::ate).tellg() <= 0)
        throw std::runtime_error("Missing or empty depth model: " + model_);
      auto net = std::make_unique<US3Net>(config_.calibration, model_);
      // Depth-only publisher. PoseOutput retains ownership of pose/tracking.
      ros_ = std::make_unique<DepthRos>(net->geometry().intrinsics());
      net_ = std::move(net);
    }
    error_.clear();
    stats_ = Stats{};
    hz_ = hz;
    latest_.configure(hz);
    std::cerr << "depth: " << status() << '\n';
  }
  std::string command(const std::string& request) {
    try {
      if (request == "stop") disable();
      else if (request == "status") { if (profile_.is_open()) profile_.flush(); }
      else if (request == "start" || request.find("start ") == 0)
        enable(rate(request == "start" ? setting("SCHUR_DEPTH_HZ","15") : request.substr(6)));
      else return "state=error error=Unknown depth command";
    } catch (const std::exception& e) {
      if (net_) return std::string("state=error error=") + e.what();
      disable(e.what());
    }
    return status();
  }
  void infer(const FrameData& frame) {
    PipelineTiming timing;
    const auto& i = frame.info;
    const auto begin = monotonicNs();
    DepthData result{i, net_->geometry().intrinsics(), net_->compute(frame.left, frame.right, timing)};
    const auto end = monotonicNs();
    const bool queued = ros_->submit(i.ros_ns, result.mm);
    modules_.onDepth(result);
    if (!stats_.completed) stats_.first = end;
    ++stats_.completed;
    stats_.last = end;
    stats_.queued += queued;
    stats_.cpu_ms += timing.cpu;
    stats_.latency_ms += (end - i.capture_ns) * 1e-6;
    if (stats_.completed % 100 == 0) std::cerr << "depth: " << status() << '\n';
    if (profile_.is_open()) {
      profile_ << i.sequence << ',' << i.stamp_ns << ',' << i.ros_ns << ',' << i.capture_ns << ','
               << begin << ',' << end << ',' << i.pose.valid << ',' << i.imu_ready << ','
               << timing.cpu << ',' << timing.downsample << ',' << timing.rectify << ','
               << timing.prefilter << ',' << timing.match << ',' << timing.filter << ',' << queued
               << ',' << timing.downsample_cpu << ',' << timing.rectify_cpu << ',' << timing.encode_cpu
               << ',' << timing.forward_cpu << ',' << timing.convert_cpu << '\n';
    }
  }
  void run() noexcept {
    setpriority(PRIO_PROCESS, 0, 3);
    try {
      if (const char* path = std::getenv("SCHUR_DEPTH_PROFILE_CSV")) {
        profile_.open(path);
        if (!profile_) std::cerr << "depth: cannot open SCHUR_DEPTH_PROFILE_CSV\n";
        else profile_ << "sequence,timestamp_ns,ros_stamp_ns,capture_ns,begin_ns,end_ns,tracking,imu_ready,"
                         "depth_cpu_ms,downsample_ms,rectify_ms,prefilter_ms,match_ms,filter_ms,ros_queued,"
                         "downsample_cpu_ms,rectify_cpu_ms,encode_cpu_ms,forward_cpu_ms,convert_cpu_ms\n";
      }
      Control control;
      const auto initial = setting("SCHUR_DEPTH","0");
      if (initial == "1") command("start");
      else if (initial != "0") disable("SCHUR_DEPTH must be 0 or 1");
      pollfd events[] = {{control.fd(), POLLIN, 0}, {wake_, POLLIN, 0}};
      while (!stopping_) {
        if (poll(events, 2, -1) < 0) {
          if (errno == EINTR) continue;
          throw std::runtime_error("depth poll failed");
        }
        if (stopping_) break;
        if (events[0].revents & POLLIN)
          control.serve([this](const std::string& s){ return command(s); });
        if (events[1].revents & POLLIN) {
          eventfd_t count;
          if (eventfd_read(wake_, &count)) continue;
          FrameData frame;
          if (net_ && latest_.take(frame)) {
            try { infer(frame); }
            catch (const std::exception& e) { disable(e.what()); }
          }
        }
      }
      disable();
    } catch (const std::exception& e) { disable(e.what()); }
    catch (...) { disable("unexpected module failure"); }
  }
};
}
std::unique_ptr<Module> depthModule(const ModuleContext& config, ModuleManager& modules,
                                     const std::string& model) {
  return std::make_unique<DepthModule>(config, modules, model);
}
} // namespace tide
