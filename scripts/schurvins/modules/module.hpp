// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <opencv2/core.hpp>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tide {

// Immutable for the lifetime of the VIO session.
struct ModuleContext {
  std::string calibration;
  unsigned width, height;
};

struct FramePose {
  bool valid = false;
  std::array<double,3> p{};
  std::array<double,4> q{{0,0,0,1}}; // x,y,z,w
};

struct FrameInfo {
  uint64_t sequence = 0;
  uint64_t capture_ns = 0;  // VI PTS on CLOCK_MONOTONIC, for latency measurements
  uint64_t stamp_ns = 0;    // acquisition time after camera/IMU offset correction
  uint64_t ros_ns = 0;
  FramePose pose;          // T_W_B at stamp_ns, before output remapping or prediction
  bool imu_ready = false;
};

struct FrameData {
  FrameInfo info;
  cv::Mat left, right; // read-only. Copy the headers to retain the owned buffers.
};
struct DepthData;

// Consumers only enqueue work. onFrame runs on VIO, onDepth on the depth
// worker. Callbacks may overlap. stop() joins the module's own producer.
class Module {
 public:
  virtual ~Module() = default;
  virtual void onFrame(const FrameData&) noexcept {}
  virtual void onDepth(const DepthData&) noexcept {}
  virtual void stop() noexcept {}
};

class ModuleManager {
 public:
  // Register before delivering the first frame. Keep every consumer alive
  // until all producer threads have stopped.
  void add(std::unique_ptr<Module> module) { modules_.emplace_back(std::move(module)); }
  ~ModuleManager() { for (auto& m : modules_) m->stop(); }
  void onFrame(const FrameData& frame) noexcept {
    for (auto& m : modules_) m->onFrame(frame);
  }
  void onDepth(const DepthData& frame) noexcept {
    for (auto& m : modules_) m->onDepth(frame);
  }
 private:
  std::vector<std::unique_ptr<Module>> modules_;
};

std::unique_ptr<Module> depthModule(const ModuleContext& context, ModuleManager& modules,
                                     const std::string& model);
int depthControl(int argc, char** argv);
}  // namespace tide
