#include "model.h"
#include "ipc.h"
#include <fstream>
#include <iostream>
#include <thread>
#include <atomic>
#include <unistd.h>

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
  using namespace ballpaper;
  char temporary[] = "/tmp/ballpaper-model-XXXXXX";
  const auto* created = mkdtemp(temporary);
  if (!created) return 1;
  const fs::path dir(created);
  try {
    setenv("XDG_CONFIG_HOME", (dir / "config").c_str(), 1);
    setenv("XDG_STATE_HOME", (dir / "state").c_str(), 1);
    fs::create_directories(dir / "config/papers");
    fs::create_directories(dir / "state/papers");
    for (const auto* file : {"layer.json", "appearance.json", "transitions.json", "picker.json"})
      writeState(dir / "config/papers" / file, {{"legacy", true}});
    writeState(dir / "state/papers/state.json", {{"version", 1}, {"outputs", Json::object()}});
    writeState(dir / "state/papers/palette.json", {{"colour", "#123456"}});
    writeState(dir / "config/ballpaper/appearance.json", {{"newer", true}});
    const auto config = configDirectory();
    check(config == dir / "config/ballpaper", "Wrong renamed config directory");
    for (const auto* file : {"layer.json", "transitions.json", "picker.json"})
      check(Json::parse(std::ifstream(config / file)).at("legacy"), "Legacy setting not migrated");
    check(Json::parse(std::ifstream(config / "appearance.json")).at("newer"), "Migration replaced newer settings");
    check(readState(statePath()) == readState(dir / "state/papers/state.json"), "Wallpaper state not migrated");
    check(fs::exists(statePath().parent_path() / "palette.json"), "Palette not migrated");
    fs::remove(config / "picker.json");
    check(!fs::exists(configDirectory() / "picker.json"), "Migration restored intentionally deleted setting");
    check(fs::exists(dir / "config/papers/picker.json"), "Migration removed original setting");
    fs::create_directories(dir / "library/sub");
    std::ofstream(dir / "library/a.jpg"); std::ofstream(dir / "library/sub/日本語.PNG");
    std::ofstream(dir / "library/ignore.txt");
    fs::create_directory_symlink(dir / "library", dir / "library/sub/loop");
    check(scanLibrary(dir / "library").size() == 2, "Library filtering / recursive scan failed");
    std::ofstream(dir / "library/motion.GIF"); std::ofstream(dir / "library/motion.apng");
    check(scanLibrary(dir / "library").size() == 4 && isVideo("motion.GIF") && isVideo("motion.apng"),
      "Animated image formats were not included in the library");
    check(validMode("cover") && !validMode("unknown"), "Mode validation failed");
    auto state = readState(dir / "state.json");
    state["outputs"]["DP-1"] = {{"path", "/a path/日本語.png"}, {"mode", "contain"}};
    writeState(dir / "state.json", state);
    check(readState(dir / "state.json") == state, "State roundtrip lost data");
    check((fs::status(dir / "state.json").permissions() & fs::perms::others_read) == fs::perms::none,
      "State permissions are not private");
    state["outputs"]["DP-1"]["mode"] = "bogus"; writeState(dir / "state.json", state);
    bool rejected = false;
    try { readState(dir / "state.json"); } catch (...) { rejected = true; }
    check(rejected, "Invalid persisted assignments accepted");
    setenv("XDG_RUNTIME_DIR", dir.c_str(), 1);
    unsetenv("BALLPAPER_SOCKET");
    setenv("PAPERS_SOCKET", (dir / "legacy.sock").c_str(), 1);
    check(socketPath() == dir / "legacy.sock", "Legacy socket override ignored");
    setenv("BALLPAPER_SOCKET", (dir / "new.sock").c_str(), 1);
    check(socketPath() == dir / "new.sock", "New socket override did not take precedence");
    unsetenv("PAPERS_SOCKET");
    unsetenv("BALLPAPER_SOCKET");
    setenv("WAYLAND_DISPLAY", "wayland-0", 1); const auto first = socketPath();
    setenv("WAYLAND_DISPLAY", "wayland-1", 1); check(socketPath() != first, "Sessions share an IPC endpoint");
    {
      Server server([](const Json& json) { return Json{{"ok", true}, {"echo", json}}; });
      bool duplicateRejected = false;
      try { Server duplicate([](const Json&) { return Json{}; }); } catch (...) { duplicateRejected = true; }
      check(duplicateRejected, "Duplicate service lock accepted");
      std::jthread thread([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
          std::vector<pollfd> fds; server.addFds(fds);
          poll(fds.data(), fds.size(), 20); server.dispatch(fds, 0);
        }
      });
      const Json command{{"command", "test"}, {"path", "quotes\" and spaces 日本語"}};
      check(request(command).at("echo") == command, "IPC did not preserve payload");
      thread.request_stop();
    }
    check(!fs::exists(socketPath()), "Socket left behind after server exit");
    fs::remove_all(dir);
    std::cout << "model and IPC checks passed\n"; return 0;
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; fs::remove_all(dir); return 1; }
}
