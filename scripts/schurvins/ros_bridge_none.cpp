// SPDX-License-Identifier: GPL-3.0-or-later
#include "ros_bridge.hpp"
#include <cstdlib>
#include <stdexcept>
#include <string>
struct RosBridge::Impl {};
RosBridge::RosBridge(const char*) {
  const char* value=std::getenv("SCHUR_ROS");
  if (value && std::string(value)!="0")
    throw std::runtime_error("ROS disabled at build time. Use SCHUR_ROS_BACKEND=native-dds or SCHUR_ROS=0");
}
RosBridge::~RosBridge()=default;
bool RosBridge::compiled() {return false;}
const char* RosBridge::backend() {return "none";}
bool RosBridge::enabled() const {return false;}
void RosBridge::submit(uint64_t,bool,const double*,const double*) {}
