// SPDX-License-Identifier: GPL-3.0-or-later
#include "control.hpp"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace tide {
namespace {
void check(int result, const char* name) {
  if (result < 0) throw std::runtime_error(std::string(name) + ": " + std::strerror(errno));
}
sockaddr_un address() {
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  const char* path = std::getenv("SCHUR_DEPTH_SOCKET");
  if (!path) path = "/run/tidesense-depth.sock";
  if (path[0] != '/' || std::strlen(path) >= sizeof(addr.sun_path))
    throw std::runtime_error("Invalid SCHUR_DEPTH_SOCKET");
  std::strcpy(addr.sun_path, path);
  return addr;
}
struct Socket {
  int fd;
  explicit Socket(int s) : fd(s) { check(s, "depth socket"); }
  ~Socket() { if (fd >= 0) close(fd); }
  void timeout(timeval t) {
    check(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t)), "depth timeout");
    check(setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof(t)), "depth timeout");
  }
};
}

Control::Control() {
  auto addr = address();
  path_ = addr.sun_path;
  Socket s(socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  auto* p = reinterpret_cast<const sockaddr*>(&addr);
  if (bind(s.fd, p, sizeof(addr)) < 0) {
    // Clean up a socket left by an interrupted VIO only if no server is listening.
    struct stat info{};
    if (errno != EADDRINUSE || lstat(path_.c_str(), &info) ||
        !S_ISSOCK(info.st_mode) || info.st_uid != geteuid() ||
        !connect(s.fd, p, sizeof(addr)) || errno != ECONNREFUSED)
      throw std::runtime_error("Cannot bind depth control socket at " + path_);
    check(unlink(path_.c_str()), "unlink stale depth socket");
    check(bind(s.fd, p, sizeof(addr)), "bind depth socket");
  }
  check(chmod(path_.c_str(), 0600), "depth control permissions");
  check(listen(s.fd, 4), "depth listen");
  fd_ = s.fd;
  s.fd = -1;
}
Control::~Control() {
  unlink(path_.c_str());
  close(fd_);
}
void Control::serve(const std::function<std::string(const std::string&)>& handle) {
  const int client = accept4(fd_, nullptr, nullptr, SOCK_CLOEXEC);
  if (client < 0) return;
  Socket s(client);
  s.timeout({0, 100000});
  char request[64];
  const auto n = recv(client, request, sizeof(request), MSG_TRUNC);
  if (n <= 0 || n > ssize_t(sizeof(request))) return;
  const auto response = handle(std::string(request, n));
  send(client, response.data(), response.size(), MSG_NOSIGNAL);
}

int depthControl(int argc, char** argv) {
  if (argc < 3 || argc > 4 || (argc == 4 && std::string(argv[2]) != "start")) {
    std::cerr << "Usage: --depth-ctl start [1..20] | stop | status\n";
    return 2;
  }
  try {
    auto addr = address();
    Socket s(socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0));
    s.timeout({8, 0});
    check(connect(s.fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)), "depth control");
    std::string command = argv[2];
    if (argc == 4) command += std::string(" ") + argv[3];
    if (command.empty() || command.size() > 64) throw std::runtime_error("Invalid depth command");
    check(send(s.fd, command.data(), command.size(), MSG_NOSIGNAL), "depth send");
    char response[1024];
    const int n = recv(s.fd, response, sizeof(response), MSG_TRUNC);
    check(n, "depth receive");
    if (!n || n > int(sizeof(response))) throw std::runtime_error("Invalid depth reply");
    const std::string message(response, n);
    std::cout << message << '\n';
    return message.find("state=error") == 0 ? 1 : 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
} // namespace tide
