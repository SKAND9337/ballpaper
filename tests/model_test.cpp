#include "model.h"
#include "ipc.h"
#include <fstream>
#include <iostream>
#include <thread>
#include <atomic>
#include <unistd.h>

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main() {
  using namespace papers;
  char temporary[] = "/tmp/papers-model-XXXXXX";
  const auto* created = mkdtemp(temporary);
  if (!created) return 1;
  const fs::path dir(created);
  try {
    fs::create_directories(dir / "library/sub");
    std::ofstream(dir / "library/a.jpg"); std::ofstream(dir / "library/sub/日本語.PNG");
    std::ofstream(dir / "library/ignore.txt");
    fs::create_directory_symlink(dir / "library", dir / "library/sub/loop");
    check(scanLibrary(dir / "library").size() == 2, "Library filtering / recursive scan failed");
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
    unsetenv("PAPERS_SOCKET");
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
