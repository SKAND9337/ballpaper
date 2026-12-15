#include "wallpaper_service.h"
#include "ipc.h"
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <csignal>
#include <thread>
#include <unistd.h>
extern char** environ;
namespace ballpaper {
namespace {
int spawn(const std::vector<std::string>& args, bool detached = false) {
  std::vector<char*> argv;
  for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
  argv.push_back(nullptr);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  sigset_t empty; sigemptyset(&empty);
  posix_spawnattr_setsigmask(&attr, &empty);
  posix_spawnattr_setpgroup(&attr, 0);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | (detached ? POSIX_SPAWN_SETSID : POSIX_SPAWN_SETPGROUP));
  pid_t pid = -1;
  const int error = posix_spawnp(&pid, argv.front(), &actions, &attr, argv.data(), environ);
  posix_spawnattr_destroy(&attr); posix_spawn_file_actions_destroy(&actions);
  if (error) throw std::runtime_error("Cannot start " + args.front() + ": " + std::strerror(error));
  return pid;
}
}
void ensureDaemon(const std::atomic_bool& alive) {
  if(!alive)throw std::runtime_error("Cancelled");
  try { request({{"command", "status"}}); }
  catch (...) {
    auto daemon = fs::read_symlink("/proc/self/exe").parent_path() / "ballpaperd";
    spawn({daemon.string()}, true);
    bool ready = false;
    for (int attempt = 0; attempt < 40; ++attempt) {
      if (!alive) throw std::runtime_error("Cancelled");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      try { request({{"command", "status"}}); ready = true; break; } catch (...) {}
    }
    if (!ready) throw std::runtime_error("Could not start ballpaperd; run it in a terminal for diagnostics");
  }
}
Json applyWallpaper(const std::string& path, const std::string& output, const std::string& mode,
                    const std::atomic_bool& alive, const std::string& picker, bool present, int handoffDuration) {
  ensureDaemon(alive);
  if(!alive)throw std::runtime_error("Cancelled");
  const auto queued = request({{"command", "apply"}, {"path", path}, {"output", output}, {"mode", mode}, {"picker",picker}, {"present",present}, {"handoff_ms",handoffDuration}});
  if (!queued.value("ok", false)) throw std::runtime_error(queued.value("error", "Apply failed"));
  for (int i = 0; i < 300; ++i) {
    if (!alive) throw std::runtime_error("Cancelled");
    const auto status = request({{"command", "status"}});
    bool waiting = false, matched = false;
    for (const auto& entry : status.at("outputs")) {
      if (output != "*" && entry.at("name") != output) continue;
      matched = true;
      if (!entry.value("error", "").empty()) throw std::runtime_error(entry["error"].get<std::string>());
      if (!entry.at("pending").is_null()) waiting = true;
      else if (entry.at("current").is_null() || entry["current"].value("path", "") != path
          || entry["current"].value("mode", "") != mode) throw std::runtime_error("Wallpaper assignment was superseded");
    }
    if (!matched) throw std::runtime_error("The selected display disconnected");
    if (!waiting) return status;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  throw std::runtime_error("Image is still loading; check ballpaperctl status");
}
}
