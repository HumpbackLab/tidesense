// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <string>
namespace tide {
class Control {
 public:
  Control();
  ~Control();
  Control(const Control&) = delete;
  Control& operator=(const Control&) = delete;
  int fd() const { return fd_; }
  void serve(const std::function<std::string(const std::string&)>& handle);
 private:
  int fd_;
  std::string path_;
};
}  // namespace tide
