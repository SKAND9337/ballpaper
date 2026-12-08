#pragma once
#include "model.h"
#include <atomic>
#include <chrono>
#include <optional>
#include <sys/types.h>

namespace ballpaper {
// Every helper is launched directly in its own process group; no shell evaluation.
class Child {
public:
  Child(const std::vector<std::string>& args, const fs::path& output = {}, const fs::path& errors = {});
  ~Child();
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;
  std::optional<int> poll();
  void stop();
  int descriptor() const { return pidfd; }
private:
  pid_t pid = -1;
  int pidfd = -1;
  std::optional<int> result;
};
struct ToolResult { int code; std::string output, error; };
ToolResult runTool(const std::vector<std::string>& args, std::chrono::seconds timeout,
                   const std::atomic_bool* alive = nullptr);
fs::path mediaPoster(const fs::path& path, const std::atomic_bool* alive = nullptr);
}
