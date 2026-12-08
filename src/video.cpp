#include "video.h"
#include <cstring>
#include <fstream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace ballpaper {
Video::Video(const std::string& output, const Json& assignment) {
  std::string temp = (fs::temp_directory_path() / "ballpaper-player-XXXXXX").string();
  if (!mkdtemp(temp.data())) throw std::runtime_error("Cannot create video workspace");
  directory = temp; socket = directory / "mpv.sock";
  const auto mode = assignment.value("mode", "cover");
  std::string options = "config=no scripts= load-scripts=no terminal=no input-default-bindings=no input-terminal=no "
    "loop-file=inf keep-open=yes osc=no osd-level=0 border=no hwdec=auto-safe background-color=#101218 "
    "mute=" + std::string(assignment.value("muted", true) ? "yes" : "no")
    + " pause=" + (assignment.value("paused", false) ? "yes" : "no")
    + " volume=" + std::to_string(assignment.value("volume", 50))
    + " input-ipc-server=" + socket.string();
  if (mode == "cover") options += " panscan=1";
  if (mode == "contain") options += " panscan=0";
  if (mode == "stretch") options += " keepaspect=no";
  if (mode == "center") options += " video-unscaled=yes";
  try {
    child = std::make_unique<Child>(std::vector<std::string>{"mpvpaper", "-o", options, "--", output,
      assignment.at("path").get<std::string>()}, directory / "stdout.log", directory / "stderr.log");
  } catch (...) { fs::remove_all(directory); throw; }
  deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
}
Video::~Video() {
  child.reset();
  if (fd >= 0) close(fd);
  std::error_code ignored; fs::remove_all(directory, ignored);
}
void Video::addFds(std::vector<pollfd>& fds) const {
  if (!error.empty()) return;
  if (child && child->descriptor() >= 0) fds.push_back({child->descriptor(), POLLIN, 0});
  if (fd >= 0) fds.push_back({fd, static_cast<short>(POLLIN | (outputBuffer.empty() ? 0 : POLLOUT)), 0});
}
int Video::timeout() const {
  if (!error.empty()) return -1;
  if (fd < 0) return 50;
  if (!loaded) return 250;
  return child->descriptor() < 0 ? 1000 : -1;
}
void Video::send(const Json& command) { outputBuffer += Json{{"command", command}}.dump() + "\n"; }
void Video::control(const std::string& property, const Json& value) {
  if (!ready()) throw std::runtime_error("Video is not ready");
  send(Json::array({"set_property", property, value}));
}
void Video::tick() {
  if (!error.empty()) return;
  if (auto code = child->poll()) {
    error = "Video helper exited (" + std::to_string(*code) + ")";
    std::ifstream log(directory / "stdout.log");
    std::string line;
    while (std::getline(log, line)) if (line.find("Error") != std::string::npos || line.find("Failed") != std::string::npos)
      error = line.substr(0, 180);
    return;
  }
  if (!loaded && std::chrono::steady_clock::now() > deadline) { error = "Video did not become ready within 20 seconds"; return; }
  if (fd < 0) {
    const int candidate = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (candidate < 0) { error = "Cannot open video control socket"; return; }
    sockaddr_un address{}; address.sun_family = AF_UNIX;
    if (socket.string().size() >= sizeof(address.sun_path)) { close(candidate); error = "Video socket path is too long"; return; }
    std::strcpy(address.sun_path, socket.c_str());
    if (connect(candidate, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) { close(candidate); return; }
    fd = candidate;
    send(Json::array({"observe_property", 1, "video-out-params"}));
  }
  while (!outputBuffer.empty()) {
    const auto count = ::send(fd, outputBuffer.data(), outputBuffer.size(), MSG_NOSIGNAL);
    if (count < 0 && errno == EINTR) continue;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
    if (count <= 0) { error = "Video control connection failed"; return; }
    outputBuffer.erase(0, count);
  }
  char bytes[8192];
  for (;;) {
    const auto count = recv(fd, bytes, sizeof(bytes), 0);
    if (count < 0 && errno == EINTR) continue;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
    if (count <= 0) { error = "Video helper disconnected"; return; }
    input.append(bytes, count);
    if (input.size() > 1024 * 1024) { error = "Video helper sent oversized data"; return; }
    for (;;) {
      const auto newline = input.find('\n');
      if (newline == std::string::npos) break;
      auto event = Json::parse(input.substr(0, newline), nullptr, false); input.erase(0, newline + 1);
      if (event.is_discarded()) continue;
      if (event.value("event", "") == "property-change" && event.value("name", "") == "video-out-params"
          && event.contains("data") && event["data"].is_object()) loaded = true;
      if (event.value("event", "") == "end-file" && event.value("reason", "") == "error")
        error = "Could not play this video";
      if (event.contains("error") && event["error"] != "success") error = "Video control failed: " + event["error"].get<std::string>();
    }
  }
}
}
