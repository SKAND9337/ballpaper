#include "process.h"
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <spawn.h>
#include <sys/file.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
namespace ballpaper {
SessionLock::SessionLock(const fs::path& path) {
  fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) throw std::runtime_error("Cannot open layer picker lock: " + std::string(std::strerror(errno)));
  if (flock(fd, LOCK_EX | LOCK_NB) == 0) return;
  const int error = errno;
  close(fd); fd = -1;
  if (error != EWOULDBLOCK && error != EAGAIN)
    throw std::runtime_error("Cannot lock layer picker: " + std::string(std::strerror(error)));
}
SessionLock::~SessionLock() { if (fd >= 0) close(fd); }
Child::Child(const std::vector<std::string>& args, const fs::path& output, const fs::path& errors) {
  if (args.empty()) throw std::runtime_error("Empty helper command");
  const auto trampoline = (fs::read_symlink("/proc/self/exe").parent_path() / "ballpaper-helper").string();
  const auto owner = std::to_string(getpid());
  std::vector<char*> argv;
  argv.push_back(const_cast<char*>(trampoline.c_str()));
  argv.push_back(const_cast<char*>(owner.c_str()));
  for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
  argv.push_back(nullptr);
  posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output.empty() ? "/dev/null" : output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errors.empty() ? "/dev/null" : errors.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  posix_spawnattr_t attr; posix_spawnattr_init(&attr);
  sigset_t empty; sigemptyset(&empty);
  posix_spawnattr_setsigmask(&attr, &empty); posix_spawnattr_setpgroup(&attr, 0);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETPGROUP);
  const int error = posix_spawnp(&pid, argv.front(), &actions, &attr, argv.data(), environ);
  posix_spawnattr_destroy(&attr); posix_spawn_file_actions_destroy(&actions);
  if (error) { pid = -1; throw std::runtime_error("Cannot start " + args.front() + ": " + std::strerror(error)); }
  pidfd = static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
}
Child::~Child() { stop(); if (pidfd >= 0) close(pidfd); }
std::optional<int> Child::poll() {
  if (result || pid < 0) return result;
  int status = 0;
  if (waitpid(pid, &status, WNOHANG) == pid) {
    result = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    pid = -1;
  }
  return result;
}
void Child::stop() {
  if (pid < 0 || poll()) return;
  kill(-pid, SIGTERM);
  for (int i = 0; i < 10 && !poll(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  if (pid >= 0) {
    kill(-pid, SIGKILL);
    int status; while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    pid = -1; result = 137;
  }
}
namespace {
struct Temporary {
  fs::path path;
  Temporary() {
    const auto* base = std::getenv("XDG_RUNTIME_DIR");
    std::string name = ((base && *base ? fs::path(base) : fs::temp_directory_path()) / "ballpaper-tool-XXXXXX").string();
    if (!mkdtemp(name.data())) throw std::runtime_error("Cannot create helper workspace");
    path = name;
  }
  ~Temporary() { std::error_code error; fs::remove_all(path, error); }
};
std::string readBounded(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string data(1024 * 1024, '\0'); file.read(data.data(), data.size()); data.resize(file.gcount()); return data;
}
}
ToolResult runTool(const std::vector<std::string>& args, std::chrono::seconds timeout, const std::atomic_bool* alive) {
  Temporary temp;
  Child child(args, temp.path / "output", temp.path / "error");
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (!child.poll()) {
    if ((alive && !*alive) || std::chrono::steady_clock::now() >= deadline)
      throw std::runtime_error(args.front() + " cancelled or timed out");
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  return {*child.poll(), readBounded(temp.path / "output"), readBounded(temp.path / "error")};
}
fs::path mediaPoster(const fs::path& path, const std::atomic_bool* alive) {
  if (!isVideo(path)) return path;
  const auto key = path.string() + std::to_string(fs::file_size(path)) + std::to_string(fs::last_write_time(path).time_since_epoch().count());
  std::uint64_t hash = 14695981039346656037ULL;
  for (const unsigned char c : key) { hash ^= c; hash *= 1099511628211ULL; }
  const auto directory = cachePath() / "posters";
  fs::create_directories(directory);
  const auto dest = directory / (std::to_string(hash) + ".png");
  if (fs::exists(dest)) return dest;
  Temporary temp;
  const auto poster = temp.path / "poster.png";
  const auto result = runTool({"ffmpeg", "-nostdin", "-v", "error", "-threads", "1", "-i", path.string(),
    "-frames:v", "1", "-vf", "scale=800:800:force_original_aspect_ratio=decrease", "-threads", "1", "-y", poster.string()},
    std::chrono::seconds(15), alive);
  if (result.code || !fs::exists(poster)) throw std::runtime_error("Could not extract a video thumbnail");
  // Copy via a unique file on the destination filesystem, then atomically publish.
  std::string staging = (directory / ".poster-XXXXXX").string();
  int fd = mkstemp(staging.data());
  if (fd < 0) throw std::runtime_error("Cannot write video thumbnail");
  close(fd);
  std::error_code error;
  fs::copy_file(poster, staging, fs::copy_options::overwrite_existing, error);
  if (!error) fs::rename(staging, dest, error);
  if (error) { fs::remove(staging); throw std::system_error(error); }
  return dest;
}
}
