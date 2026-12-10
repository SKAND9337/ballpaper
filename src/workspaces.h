#pragma once
#include "model.h"
#include <chrono>
#include <poll.h>

namespace ballpaper {
// Nonblocking Umbriel event subscription. No helper process or periodic queries.
class Workspaces {
public:
  Workspaces();
  ~Workspaces();
  Workspaces(const Workspaces&)=delete;
  std::size_t addFds(std::vector<pollfd>& fds);
  void dispatch(const std::vector<pollfd>& fds,std::size_t index);
  void tick();
  Json rows=Json::array();
  bool connected=false;
  std::string error;
private:
  void disconnect(const std::string& message);
  std::string path, input, output, session;
  std::size_t sent=0;
  int fd=-1;
  std::chrono::steady_clock::time_point retry{},deadline{};
};
}
