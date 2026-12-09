#pragma once
#include "model.h"
#include <atomic>
#include <chrono>
#include <optional>
#include <sys/types.h>

namespace ballpaper {
// Nonblocking process lock. Keep its inode so competing launches cannot race.
class SessionLock {
public:
  explicit SessionLock(const fs::path& path);
  ~SessionLock();
  SessionLock(const SessionLock&) = delete;
  SessionLock& operator=(const SessionLock&) = delete;
  bool acquired() const { return fd >= 0; }
private:
  int fd = -1;
};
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
