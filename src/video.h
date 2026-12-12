#pragma once
#include "model.h"
#include <memory>
#include <poll.h>
namespace ballpaper {
class Runtime;
class Video {
public:
  Video(Runtime &runtime, const std::string &output, const Json &assignment);
  ~Video();
  void addFds(std::vector<pollfd> &fds) const;
  void tick();
  int timeout() const;
  bool ready() const;
  bool running() const;
  void control(const std::string &property, const Json &value);
  Json status() const;
  std::string error;

private:
  struct State;
  std::unique_ptr<State> state;
};
} // namespace ballpaper
