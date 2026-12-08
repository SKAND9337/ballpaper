#pragma once
#include "process.h"
#include <memory>
#include <poll.h>
namespace ballpaper {
class Video {
public:
  Video(const std::string& output, const Json& assignment);
  ~Video();
  void addFds(std::vector<pollfd>& fds) const;
  void tick();
  int timeout() const;
  bool ready() const { return loaded && error.empty(); }
  bool running() const { return child && error.empty(); }
  void control(const std::string& property, const Json& value);
  std::string error;
private:
  void send(const Json& command);
  std::unique_ptr<Child> child;
  fs::path directory, socket;
  int fd = -1;
  bool loaded = false;
  std::string input, outputBuffer;
  std::chrono::steady_clock::time_point deadline;
};
}
