#pragma once
#include "model.h"
#include <chrono>
#include <poll.h>
#include <future>

namespace ballpaper {
Json niriWorkspaceEvent(Json rows,const Json& event,const std::string& session);
Json hyprlandWorkspaceSnapshot(const Json& workspaces,const Json& monitors,const std::string& session);
// Event subscriptions; Hyprland snapshots are fetched off the main thread.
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
  std::string provider="Umbriel";
private:
  void disconnect(const std::string& message);
  std::string path, input, output, session;
  std::size_t sent=0;
  int fd=-1;
  std::chrono::steady_clock::time_point retry{},deadline{};
  bool refreshNeeded=false;
  std::atomic_bool alive=true;
  std::future<Json> snapshot;
  std::uint64_t generation=0;
};
}
