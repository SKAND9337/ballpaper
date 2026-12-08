#include "online.h"
#include "theme.h"
#include <iostream>
#include <fstream>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main(int argc, char** argv) {
  using namespace ballpaper;
  if (argc > 1 && std::string(argv[1]) == "--emit") { std::cout << argv[2]; return 0; }
  if (argc > 1 && std::string(argv[1]) == "--wait") { for (;;) pause(); }
  try {
    const auto self = fs::read_symlink("/proc/self/exe").string();
    const auto argument = "spaces 'quotes' \"double\" $dollar `backtick` 日本語";
    auto result = runTool({self, "--emit", argument}, std::chrono::seconds(5));
    require(result.code == 0 && result.output == argument, "Helper changed argument bytes");
    std::atomic_bool cancelled = false;
    const auto begin = std::chrono::steady_clock::now();
    bool stopped = false;
    try { runTool({self, "--wait"}, std::chrono::seconds(30), &cancelled); } catch (...) { stopped = true; }
    require(stopped && std::chrono::steady_clock::now() - begin < std::chrono::seconds(2), "Helper cancellation stalled");
    result = runTool({"/this/helper/does/not/exist"}, std::chrono::seconds(5));
    require(result.code == 127, "Missing helper exit was lost");
    require(validHex("#aB1234") && !validHex("#12345g") && !validHex("blue"), "Hex validation failed");
    Json palette{{"colors", {{"primary", {{"dark", {{"color", "#112233"}}}, {"light", {{"color", "#ddeeff"}}}}}}}};
    selectPaletteMode(palette, "dark"); setPaletteRole(palette, "primary", "dark", "#AABBCC");
    require(palette["colors"]["primary"]["default"]["color"] == "#aabbcc", "Edited default not updated");
    selectPaletteMode(palette, "light");
    require(palette["colors"]["primary"]["default"]["color"] == "#ddeeff", "Mode isolation failed");
    Json row{{"id", "abc123"}, {"purity", "sfw"}, {"path", "https://w.wallhaven.cc/full/ab/wallhaven-abc123.png"},
      {"resolution", "1920x1080"}, {"thumbs", {{"large", "https://th.wallhaven.cc/lg/ab/abc123.jpg"}}}};
    Json response{{"meta", {{"current_page", 1}, {"last_page", 3}}}, {"data", Json::array({row})}};
    auto found = parseWallhaven(response, "/library");
    require(found.items.size() == 1 && found.items[0].path == "/library/Wallhaven/wallhaven-abc123.png", "Search mapping failed");
    response["data"][0]["id"] = "../bad";
    require(parseWallhaven(response, "/library").items.empty(), "Unsafe identifier accepted");
    response["data"][0] = row; response["data"][0]["path"] = "file:///etc/passwd";
    require(parseWallhaven(response, "/library").items.empty(), "Unexpected download source accepted");
    response["data"][0] = row; response["data"][0]["purity"] = "nsfw";
    require(parseWallhaven(response, "/library").items.empty(), "SFW query accepted wrong purity");
    std::cout << "helper, palette and provider checks passed\n";
    return 0;
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
