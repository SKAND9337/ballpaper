#include "runtime.h"
#include "ipc.h"
#include "theme.h"
#include "online.h"
#include "slices.h"
#include "layer_config.h"
#include "appearance.h"
#include "glass.h"
#include <fstream>
#include <future>
#include "core/deferred_call.h"
#include "core/input/key_modifiers.h"
#include "render/scene/rect_node.h"
#include "render/scene/text_node.h"
#include "ui/controls/image.h"
#include "wayland/toplevel_surface.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <linux/input-event-codes.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

extern char** environ;
namespace papers {
namespace {
constexpr auto ink = rgbHex(0xf3f0e8), muted = rgbHex(0x999fa6), accent = rgbHex(0xeac59b);
struct Hit { float x, y, w, h; std::function<void()> action; };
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
Json applyWallpaper(const std::string& path, const std::string& output, const std::string& mode,
                    const std::atomic_bool& alive) {
  try { request({{"command", "status"}}); }
  catch (...) {
    auto daemon = fs::read_symlink("/proc/self/exe").parent_path() / "papersd";
    spawn({daemon.string()}, true);
    bool ready = false;
    for (int attempt = 0; attempt < 40; ++attempt) {
      if (!alive) throw std::runtime_error("Cancelled");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      try { request({{"command", "status"}}); ready = true; break; } catch (...) {}
    }
    if (!ready) throw std::runtime_error("Could not start papersd; run it in a terminal for diagnostics");
  }
  const auto queued = request({{"command", "apply"}, {"path", path}, {"output", output}, {"mode", mode}});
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
  throw std::runtime_error("Image is still loading; check papersctl status");
}
}

class Picker {
public:
  explicit Picker(fs::path directory, bool settings = false) : directory(std::move(directory)), window(runtime.connection) {
    try { layerConfig = loadLayerConfig(); } catch (const std::exception& e) { settingsStatus = e.what(); }
    layerSettings = settings;
    try { appearance = savedAppearance = loadAppearance(); } catch (const std::exception& e) { appearanceStatus = e.what(); }
    window.setRenderContext(&runtime.renderer);
    window.setConfigureCallback([this](auto, auto) { invalidate(); });
    window.setScaleChangedCallback([this](float) { invalidate(); });
    window.setClosedCallback([this] { running = false; });
    window.setPrepareFrameCallback([this](bool, bool) {
      if (dirty) rebuild();
      if (root) root->layout(window.renderTarget().renderer());
    });
    window.setFrameTickCallback([this](float dt) {
      if (fadeNode && fade < 1) {
        fade = std::min(1.0F, fade + std::max(dt, 1.0F) / 160.0F);
        fadeNode->setOpacity(fade);
        window.requestRedraw();
        if (fade < 1) window.requestFrameTick();
      }
    });
    runtime.connection.setPointerEventCallback([this](const PointerEvent& event) { pointer(event); });
    runtime.connection.setKeyboardEventCallback([this](const KeyboardEvent& event) { keyboard(event); });
    runtime.connection.setOutputChangeCallback([this] { invalidate(); });
    if (!window.initialize(nullptr, {.width = 1160, .height = 760, .minWidth = 720, .minHeight = 540,
        .title = "Papers", .appId = "papers"})) throw std::runtime_error("Cannot create Papers window");
    rescan(); invalidate();
  }
  ~Picker() {
    alive = false;
    for (auto& worker : workers) if (worker.valid()) worker.wait();
    runtime.connection.setPointerEventCallback({}); runtime.connection.setKeyboardEventCallback({});
    runtime.connection.setOutputChangeCallback({});
    window.setSceneRoot(nullptr); root.reset();
  }
  void run() { runtime.run([this] { return running; }); }
private:
  Runtime runtime;
  fs::path directory;
  ToplevelSurface window;
  std::unique_ptr<RectNode> root;
  std::vector<Item> items;
  std::vector<std::size_t> filtered;
  std::vector<Hit> hits;
  std::vector<GlassControl> controls;
  Appearance appearance, savedAppearance;
  bool appearanceTab = false, pointerInside = false, pointerDown = false, draggingOpacity = false;
  std::string appearanceStatus = "Preview changes immediately. Save to keep them.";
  std::vector<std::future<void>> workers;
  bool running = true, dirty = true, grid = false, busy = false, scanning = false, about = false;
  std::atomic_bool alive = true;
  std::size_t selected = 0, page = 0;
  std::string query, pathDraft, status = "Choose an image to make it yours.", output = "*", mode = "cover";
  bool editingPath = false, editingSearch = false, colors = false, remote = false, replaceInput = false;
  int remotePage = 1, remoteLastPage = 1;
  Json palette = Json::object(), generated = Json::object();
  std::string colorMode = "dark", scheme = "comfort", editingRole, hexDraft;
  bool replaceHex = false;
  LayerConfig layerConfig;
  bool layerSettings = false, editingBorder = false;
  int settingsRow = 0;
  std::string settingsStatus = "Save your style, then try the selector. Escape returns here.";
  std::size_t rolePage = 0;
  bool paused = false, mutedAudio = true;
  int volume = 50;
  float px = 0, py = 0, fade = 1;
  Node* fadeNode = nullptr;
  std::uint64_t scanGeneration = 0;

  void invalidate() { dirty = true; window.requestUpdate(); }
  void launch(std::function<void()> task) {
    std::erase_if(workers, [](auto& worker) {
      if (worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
      worker.get(); return true;
    });
    workers.push_back(std::async(std::launch::async, std::move(task)));
  }
  void rescan() {
    if (remote) { searchRemote(remotePage); return; }
    scanning = true;
    const auto generation = ++scanGeneration;
    const auto path = directory;
    launch([this, path, generation] {
      std::string error;
      std::vector<Item> result;
      try {
        if (!fs::is_directory(path)) error = "Folder not found. Use Folder or Ctrl+L to choose another.";
        else result = scanLibrary(path, &alive);
      } catch (const std::exception& e) { error = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, generation, result = std::move(result), error] mutable {
        if (!alive || generation != scanGeneration || remote) return;
        items = std::move(result); scanning = false; selected = 0; page = 0;
        status = error.empty() ? "Choose an image to make it yours." : error;
        filter(); invalidate();
      });
    });
    invalidate();
  }
  void filter() {
    filtered.clear();
    const auto needle = lower(query);
    for (std::size_t i = 0; i < items.size(); ++i)
      if (remote || needle.empty() || lower(items[i].name).find(needle) != std::string::npos) filtered.push_back(i);
    selected = std::min(selected, filtered.empty() ? 0UL : filtered.size() - 1);
    page = 0;
  }
  void localLibrary() {
    layerSettings = editingBorder = false;
    remote = colors = about = false; query.clear(); editingSearch = false; rescan();
  }
  void searchRemote(int number = 1) {
    if (busy) return;
    layerSettings = editingBorder = false;
    remote = true; colors = about = false; editingSearch = editingPath = false; ++scanGeneration; scanning = false;
    const auto search = query; const auto library = directory;
    work([this, search, number, library] {
      auto results = searchWallhaven(search, number, library, &alive);
      DeferredCall::callLater([this, results = std::move(results)] mutable {
        if (!alive || !remote) return;
        items = std::move(results.items); remotePage = results.page; remoteLastPage = results.lastPage;
        selected = page = 0; filter(); invalidate();
      });
      return std::string("Wallhaven · SFW results. Enter searches; applying downloads the original.");
    });
  }
  void browsePage(bool next) {
    const auto count = grid ? 6UL : 5UL;
    if (next) {
      if (page + count < filtered.size()) page += count;
      else if (remote && remotePage < remoteLastPage) searchRemote(remotePage + 1);
    } else {
      if (page >= count) page -= count;
      else if (remote && remotePage > 1) searchRemote(remotePage - 1);
      else page = 0;
    }
    invalidate();
  }
  void select(std::size_t index) {
    if (index >= filtered.size()) return;
    selected = index; fade = 0.5F; invalidate(); window.requestFrameTick();
  }
  void work(std::function<std::string()> task) {
    if (busy) return;
    busy = true; status = "Working…"; invalidate();
    launch([this, task = std::move(task)] {
      std::string message;
      try { message = task(); } catch (const std::exception& e) { message = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, message] {
        if (!alive) return;
        busy = false; status = message; invalidate();
      });
    });
  }
  void apply() {
    if (filtered.empty()) return;
    const auto item = items[filtered[selected]];
    const auto target = output, fit = mode;
    paused = false; mutedAudio = true; volume = 50;
    work([this, item, target, fit] { const auto path = downloadWallhaven(item, &alive); applyWallpaper(path.string(), target, fit, alive); return "Wallpaper applied. You can close the picker."; });
  }
  void theme() {
    layerSettings = editingBorder = false;
    about = false; colors = true; editingSearch = editingPath = false;
    if (palette.empty()) {
      try {
        std::ifstream file(palettePath());
        if (file) { palette = Json::parse(file); validatePalette(palette); generated = palette; colorMode = palette.value("mode", "dark"); status = "Saved palette loaded. Select a role to edit its hex colour."; }
      } catch (...) { palette = Json::object(); }
      if (palette.empty()) generateColors();
    }
    invalidate();
  }
  void generateColors() {
    if (filtered.empty() || busy) return;
    const auto item = items[filtered[selected]];
    const auto selectedScheme = scheme;
    work([this, item, selectedScheme] {
      auto result = generatePalette(downloadWallhaven(item, &alive), selectedScheme, &alive);
      DeferredCall::callLater([this, result = std::move(result)] mutable {
        if (!alive) return;
        palette = std::move(result); generated = palette; rolePage = 0; editingRole.clear();
        selectPaletteMode(palette, colorMode); invalidate();
      });
      return "Palette ready. Select a role to edit its hex colour.";
    });
  }
  void saveColors(bool applyTemplates) {
    if (palette.empty() || busy) return;
    try { selectPaletteMode(palette, colorMode); }
    catch (const std::exception& e) { status = e.what(); invalidate(); return; }
    const auto data = palette;
    work([this, data, applyTemplates] {
      writeState(palettePath(), data);
      if (!applyTemplates) return std::string("Palette saved in Papers, including your edits.");
      applyPalette(data, &alive);
      return std::string("Edited colours exported to Hellwal's output folder.");
    });
  }
  void playback(const std::string& property, const Json& value) {
    const auto target = output;
    work([target, property, value] {
      auto result = request({{"command", "playback"}, {"output", target}, {"property", property}, {"value", value}});
      if (!result.value("ok", false)) throw std::runtime_error(result.value("error", "Playback control failed"));
      return std::string("Playback updated on the selected display(s).");
    });
  }
  void nextOutput() {
    std::vector<std::string> names{"*"};
    for (const auto& entry : runtime.connection.outputs()) names.push_back(entry.connectorName);
    auto it = std::find(names.begin(), names.end(), output);
    output = it == names.end() || ++it == names.end() ? "*" : *it;
    invalidate();
  }
  void nextMode() {
    const std::vector<std::string> modes{"cover", "contain", "stretch", "center"};
    auto it = std::find(modes.begin(), modes.end(), mode);
    mode = ++it == modes.end() ? modes.front() : *it; invalidate();
  }
  void beginPath() { layerSettings = editingBorder = false; editingPath = true; editingSearch = false; replaceInput = true; pathDraft = directory.string(); invalidate(); }
  void paste() {
    const auto field = editingBorder ? "border" : !editingRole.empty() ? "role" : editingPath ? "path" : "search";
    const auto role = editingRole;
    work([this, field = std::string(field), role] {
      const auto result = runTool({"wl-paste", "--no-newline", "--type", "text"}, std::chrono::seconds(3), &alive);
      if (result.code) throw std::runtime_error("No text is available on the clipboard");
      auto value = result.output.substr(0, 4096);
      std::erase(value, '\n'); std::erase(value, '\r');
      DeferredCall::callLater([this, value, field, role] {
        if (!alive) return;
        if (field == "border" && editingBorder) { hexDraft = value; replaceHex = false; }
        else if (field == "role" && editingRole == role) { hexDraft = value; replaceHex = false; }
        else if ((field == "path" && editingPath) || (field == "search" && editingSearch)) {
          auto& text = editingPath ? pathDraft : query;
          if (replaceInput) text.clear();
          text += value; replaceInput = false;
          if (editingSearch && !remote) filter();
        }
        invalidate();
      });
      return std::string("Pasted clipboard text.");
    });
  }
  void pointer(const PointerEvent& event) {
    if (event.surface != window.wlSurface()) return;
    if (event.type == PointerEvent::Type::Leave) { pointerInside = pointerDown = draggingOpacity = false; updateControls(); }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) pointerInside = true;
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT) {
      pointerDown = event.pressed;
      if (!event.pressed) draggingOpacity = false;
      updateControls();
    }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      px = event.sx; py = event.sy; updateControls();
      if (draggingOpacity) setOpacityFromPointer();
      if (event.type == PointerEvent::Type::Enter) runtime.connection.setCursorShape(event.serial, 1);
    }
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT && event.pressed) {
      if (layerSettings && appearanceTab && py >= 194 && py <= 226 && px >= 216 && px <= window.width() - 30) {
        draggingOpacity = true; setOpacityFromPointer(); return;
      }
      if (py < 58 && px > 180 && px < window.width() - 60) { window.beginMove(event.serial); return; }
      for (const auto& hit : hits) if (px >= hit.x && px < hit.x + hit.w && py >= hit.y && py < hit.y + hit.h) {
        auto action = hit.action; action(); return;
      }
      editingPath = editingSearch = false;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && colors && !palette.empty()) {
      if (event.axisValue > 0 && rolePage + colorPageSize() < palette["colors"].size()) rolePage += colorPageSize();
      else if (event.axisValue < 0) rolePage = rolePage >= colorPageSize() ? rolePage - colorPageSize() : 0;
      invalidate(); return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && !layerSettings && !filtered.empty()) {
      const auto step = grid ? 6UL : 5UL;
      if (event.axisValue > 0 && page + step < filtered.size()) page += step;
      else if (event.axisValue < 0) page = page >= step ? page - step : 0;
      invalidate();
    }
  }
  void keyboard(const KeyboardEvent& event) {
    if (!event.pressed || event.preedit) return;
    if (event.sym == XKB_KEY_F2) { openLayerSettings(); return; }
    if (event.sym == XKB_KEY_F3) { openLayerSettings(); appearanceTab = true; invalidate(); return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_l || event.sym == XKB_KEY_L)) { beginPath(); return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_f || event.sym == XKB_KEY_F)) {
      layerSettings = editingBorder = false;
      editingSearch = true; editingPath = false; replaceInput = true; invalidate(); return;
    }
    if ((editingPath || editingSearch || !editingRole.empty() || editingBorder) && (event.modifiers & KeyMod::Ctrl)) {
      if (event.sym == XKB_KEY_a || event.sym == XKB_KEY_A) { replaceInput = replaceHex = true; invalidate(); return; }
      if (event.sym == XKB_KEY_v || event.sym == XKB_KEY_V) { paste(); return; }
    }
    if (event.sym == XKB_KEY_Escape) {
      if (editingBorder) editingBorder = false;
      else if (layerSettings) layerSettings = false;
      else if (!editingRole.empty()) editingRole.clear();
      else if (colors) colors = false;
      else if (about) about = false;
      else if (editingPath || editingSearch) { editingPath = editingSearch = false; }
      else running = false;
      invalidate(); return;
    }
    if (layerSettings) {
      if (appearanceTab) {
        if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveAppAppearance();
        else if (event.sym == XKB_KEY_Return) saveAppAppearance();
        else if (event.sym == XKB_KEY_Left) changeOpacity(-5);
        else if (event.sym == XKB_KEY_Right) changeOpacity(5);
        else if (event.sym == XKB_KEY_Home) { appearance.opacity = 0; previewAppearance(); }
        else if (event.sym == XKB_KEY_End) { appearance.opacity = 100; previewAppearance(); }
        else if (event.sym == XKB_KEY_g) { appearance.glassButtons = !appearance.glassButtons; previewAppearance(); }
        invalidate(); return;
      }
      if (editingBorder) {
        if (event.sym == XKB_KEY_Return) {
          if (validHex(hexDraft)) { layerConfig.borderColor = lower(hexDraft); editingBorder = false; settingsStatus = "Border colour updated. Save to keep it."; }
          else settingsStatus = "Enter a border colour as #RRGGBB.";
        } else if (event.sym == XKB_KEY_BackSpace) {
          if (replaceHex) hexDraft.clear(); else if (!hexDraft.empty()) hexDraft.pop_back();
          replaceHex = false;
        } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
          if (replaceHex) { hexDraft.clear(); replaceHex = false; }
          if (hexDraft.size() < 7) hexDraft += static_cast<char>(event.utf32);
        }
      } else if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveLayerSettings(false);
      else if (event.sym == XKB_KEY_Return) saveLayerSettings(true);
      else if (event.sym == XKB_KEY_Up) settingsRow = (settingsRow + 6) % 7;
      else if (event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab) settingsRow = (settingsRow + 1) % 7;
      else if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Right) adjustLayerSetting(settingsRow, event.sym == XKB_KEY_Right ? 1 : -1);
      invalidate(); return;
    }
    if (colors && (event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) { saveColors(false); return; }
    if (colors && !editingRole.empty()) {
      if (event.sym == XKB_KEY_Return) {
        try { setPaletteRole(palette, editingRole, colorMode, hexDraft); status = "Colour updated. Save or apply the palette to keep it."; editingRole.clear(); }
        catch (const std::exception& e) { status = e.what(); }
      } else if (event.sym == XKB_KEY_BackSpace) {
        if (replaceHex) hexDraft.clear();
        else if (!hexDraft.empty()) hexDraft.pop_back();
        replaceHex = false;
      } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
        if (replaceHex) { hexDraft.clear(); replaceHex = false; }
        if (hexDraft.size() < 7) hexDraft += static_cast<char>(event.utf32);
      }
      invalidate(); return;
    }
    if (colors) {
      if (event.sym == XKB_KEY_g) generateColors();
      if (event.sym == XKB_KEY_l) {
        colorMode = colorMode == "dark" ? "light" : "dark";
        if (!palette.empty()) selectPaletteMode(palette, colorMode);
      }
      if (!palette.empty()) {
        if (event.sym == XKB_KEY_Page_Down && rolePage + colorPageSize() < palette["colors"].size()) rolePage += colorPageSize();
        if (event.sym == XKB_KEY_Page_Up) rolePage = rolePage >= colorPageSize() ? rolePage - colorPageSize() : 0;
        if (event.sym == XKB_KEY_Return) {
          editingRole = colorRoles().at(rolePage);
          hexDraft = palette["colors"][editingRole][colorMode]["color"].get<std::string>(); replaceHex = true;
        }
      }
      invalidate(); return;
    }
    if (event.sym == XKB_KEY_Return) {
      if (editingPath) { directory = fs::absolute(pathDraft); editingPath = false; remote = false; rescan(); }
      else if (editingSearch) { editingSearch = false; if (remote) searchRemote(); else invalidate(); }
      else apply();
      return;
    }
    if (editingPath || editingSearch) {
      auto& text = editingPath ? pathDraft : query;
      if (event.sym == XKB_KEY_BackSpace && replaceInput) { text.clear(); replaceInput = false; }
      else if (event.sym == XKB_KEY_BackSpace && !text.empty()) {
        auto start = text.size() - 1;
        while (start && (static_cast<unsigned char>(text[start]) & 0xc0) == 0x80) --start;
        text.erase(start);
      } else if (event.utf32 >= 32 && event.utf32 != 127 && !(event.modifiers & (KeyMod::Ctrl | KeyMod::Alt | KeyMod::Super))) {
        if (replaceInput) { text.clear(); replaceInput = false; }
        char encoded[5]{};
        const int count = xkb_keysym_to_utf8(event.sym, encoded, sizeof(encoded));
        if (count > 1) text.append(encoded, static_cast<std::size_t>(count - 1));
      }
      if (editingSearch && !remote) filter();
      invalidate(); return;
    }
    if (event.sym == XKB_KEY_c) { theme(); return; }
    if (event.sym == XKB_KEY_w) { query.clear(); searchRemote(); return; }
    if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Up) { if (selected) select(selected - 1); }
    if (event.sym == XKB_KEY_Right || event.sym == XKB_KEY_Down) select(selected + 1);
    const auto step = grid ? 6UL : 5UL;
    if (selected < page || selected >= page + step) { page = selected / step * step; invalidate(); }
    if (event.sym == XKB_KEY_g) { grid = !grid; page = 0; invalidate(); }
  }
  RectNode* rect(Node& parent, float x, float y, float w, float h, Color fill, float radius = 0) {
    auto node = std::make_unique<RectNode>(); auto* ptr = node.get();
    node->setPosition(x, y); node->setSize(w, h); node->setStyle({.fill = fill, .radius = radius});
    parent.addChild(std::move(node)); return ptr;
  }
  void text(Node& parent, float x, float y, const std::string& value, float size, Color color, float width = 0) {
    auto node = std::make_unique<TextNode>();
    node->setPosition(x, y + size); node->setSize(width ? width : 600, size + 8);
    node->setText(value); node->setFontSize(size); node->setColor(color);
    node->setMaxWidth(width); node->setMaxLines(1);
    parent.addChild(std::move(node));
  }
  void button(float x, float y, float w, const std::string& label, std::function<void()> action, bool strong = false) {
    auto* shadow = rect(*root, x, y + 2, w, 38, rgba(0,0,0,0), 9);
    auto* body = rect(*root, x, y, w, 38, rgba(0,0,0,0), 9);
    auto* reflection = rect(*root, x + 1, y + 1, w - 2, 18, rgba(0,0,0,0), 8);
    const bool hovered = pointerInside && px >= x && px < x + w && py >= y && py < y + 38;
    controls.push_back({body, reflection, shadow, strong, hovered, hovered && pointerDown, label == "×"});
    styleGlass(controls.back(), appearance.glassButtons);
    const float padding = std::min(14.0F, w * 0.2F);
    text(*root, x + padding, y + 8, label, 13, strong && !appearance.glassButtons ? rgbHex(0x202226) : ink, w - padding * 2);
    hits.push_back({x, y, w, 38, std::move(action)});
  }
  void updateControls() {
    bool changed = false;
    for (auto& control : controls) {
      const auto* node = control.body;
      const bool hovered = pointerInside && px >= node->x() && px < node->x() + node->width()
        && py >= node->y() && py < node->y() + node->height();
      const bool pressed = hovered && pointerDown;
      if (hovered == control.hovered && pressed == control.pressed) continue;
      control.hovered = hovered; control.pressed = pressed; styleGlass(control, appearance.glassButtons); changed = true;
    }
    if (changed) window.requestRedraw();
  }
  void previewAppearance() {
    appearanceStatus = "Preview changes immediately. Save to keep them.";
    invalidate();
  }
  void changeOpacity(float delta) { appearance.opacity = std::clamp(appearance.opacity + delta, 0.0F, 100.0F); previewAppearance(); }
  void setOpacityFromPointer() {
    const float width = window.width() - 216 - 30;
    appearance.opacity = std::round(std::clamp((px - 216) / width, 0.0F, 1.0F) * 100);
    previewAppearance();
  }
  void saveAppAppearance() {
    try { saveAppearance(appearance); savedAppearance = appearance; appearanceStatus = "Appearance saved."; }
    catch (const std::exception& e) { appearanceStatus = e.what(); }
    invalidate();
  }
  void renderAppearance(float left, float area, float w, float h) {
    text(*root, left, 123, "Live preview · backgrounds fade; text and wallpapers stay clear", 12, muted, area);
    text(*root, left, 161, "Background opacity", 14, ink, area - 230);
    button(w - 240, 150, 34, "−", [this] { changeOpacity(-5); });
    text(*root, w - 188, 161, std::to_string(static_cast<int>(std::round(appearance.opacity))) + "%", 14, ink, 100);
    button(w - 64, 150, 34, "+", [this] { changeOpacity(5); });
    rect(*root, left, 206, area, 4, rgbHex(0x444953), 2);
    rect(*root, left, 206, area * appearance.opacity / 100, 4, accent, 2);
    rect(*root, left + (area - 14) * appearance.opacity / 100, 201, 14, 14, ink, 7);
    text(*root, left, 237, "0% transparent", 11, muted, area / 2);
    text(*root, w - 136, 237, "100% opaque", 11, muted, 106);
    text(*root, left, 281, "Button finish", 14, ink, area - 230);
    button(w - 230, 270, 200, appearance.glassButtons ? "Glass" : "Flat", [this] {
      appearance.glassButtons = !appearance.glassButtons; previewAppearance();
    }, appearance.glassButtons);
    text(*root, left, 327, "Glass uses a tinted surface, soft reflection and fine rim.", 12, muted, area);
    text(*root, left, 355, "Desktop blur is supplied by your compositor.", 12, muted, area);
    text(*root, left, 383, "Arrow keys adjust opacity · G changes finish · Ctrl+S saves", 11, muted, area);
    text(*root, left, h - 96, appearanceStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { appearance = {}; previewAppearance(); });
    button(w - 278, h - 60, 100, "Revert", [this] { appearance = savedAppearance; appearanceStatus = "Saved appearance restored."; invalidate(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveAppAppearance(); }, true);
  }
  void picture(Node& parent, const Item& item, float x, float y, float w, float h, bool chosen) {
    auto image = std::make_unique<Image>();
    image->setPosition(x, y); image->setSize(w, h); image->setFit(ImageFit::Cover); image->setRadius(12);
    image->setBorder(chosen ? accent : rgbHex(0x30353b), chosen ? 2 : 0);
    image->setScrim({.direction = GradientDirection::Vertical,
      .stops = {{{0, rgba(0,0,0,0)}, {0.5F, rgba(0,0,0,0)}, {0.8F, rgba(0,0,0,0.3F)}, {1, rgba(0,0,0,0.75F)}}}, .enabled = true});
    image->setSourceFile(window.renderTarget().renderer(), (item.preview.empty() || fs::exists(item.path)) ? item.path : item.preview, {.targetSize = 600});
    if (chosen) { fadeNode = image.get(); image->setOpacity(fade); }
    parent.addChild(std::move(image));
  }
  void openLayerSettings() {
    appearanceTab = false;
    layerSettings = true; colors = about = editingPath = editingSearch = editingBorder = false;
    editingRole.clear(); invalidate();
  }
  void adjustLayerSetting(int row, int direction) {
    settingsRow = row;
    switch (row) {
      case 0: layerConfig.height = std::clamp(layerConfig.height + direction * 5, 10.0F, 100.0F); break;
      case 1: layerConfig.position = std::clamp(layerConfig.position + direction * 5, 0.0F, 100.0F); break;
      case 2: layerConfig.gap = std::clamp(layerConfig.gap + direction * 2, 0.0F, 80.0F); break;
      case 3: layerConfig.angle = std::clamp(layerConfig.angle + direction * 2, -35.0F, 35.0F); break;
      case 4: layerConfig.radius = std::clamp(layerConfig.radius + direction * 4, 0.0F, 80.0F); break;
      case 5: layerConfig.borderWidth = std::clamp(layerConfig.borderWidth + direction, 0.0F, 12.0F); break;
      case 6: editingBorder = true; hexDraft = layerConfig.borderColor; replaceHex = true; break;
    }
    settingsStatus = "Unsaved changes. Save or try the selector to keep them."; invalidate();
  }
  void saveLayerSettings(bool preview) {
    if (busy) return;
    try {
      if (editingBorder) {
        if (!validHex(hexDraft)) throw std::runtime_error("Enter a border colour as #RRGGBB.");
        layerConfig.borderColor = lower(hexDraft); editingBorder = false;
      }
      layerConfig.directory = directory.string(); saveLayerConfig(layerConfig);
      settingsStatus = "Saved. Your hotkey will use this style and library.";
      if (preview) {
        const auto executable = fs::read_symlink("/proc/self/exe").string();
        work([this, executable] {
          const auto result = runTool({executable, "--layer"}, std::chrono::hours(24), &alive);
          const auto message = result.code ? "Layer failed: " + result.error.substr(0, 180) : "Selector closed. Settings are saved.";
          DeferredCall::callLater([this, message] { if (alive) { settingsStatus = message; invalidate(); } });
          return message;
        });
      }
    } catch (const std::exception& e) { settingsStatus = e.what(); }
    invalidate();
  }
  void renderLayerSettings(float left, float area, float w, float h) {
    text(*root, left, 123, "Hotkey command: papers --layer · F2 opens these settings", 12, muted, area);
    const std::vector<std::string> labels{"Band height", "Band position", "Gap between slices", "Slice angle", "Corner radius", "Border width", "Border colour"};
    const auto number = [](float value) { return std::to_string(static_cast<int>(std::round(value))); };
    const std::vector<std::string> values{number(layerConfig.height) + "% of screen", number(layerConfig.position) + "% (top to bottom)",
      number(layerConfig.gap) + " px", number(layerConfig.angle) + " degrees", layerConfig.radius == 0 ? "Straight" : number(layerConfig.radius) + " px rounded",
      layerConfig.borderWidth == 0 ? "None" : number(layerConfig.borderWidth) + " px", editingBorder ? hexDraft + "|" : layerConfig.borderColor};
    for (int i = 0; i < 7; ++i) {
      const float y = 146 + i * 42;
      text(*root, left, y + 10, labels[i], 13, settingsRow == i ? accent : ink, area - 260);
      if (i == 6) {
        rect(*root, w - 246, y + 7, 24, 24, rgbHex(std::stoul(layerConfig.borderColor.substr(1), nullptr, 16)), 4);
        button(w - 212, y, 182, values[i], [this, i] { adjustLayerSetting(i, 1); }, editingBorder);
      } else {
        button(w - 270, y, 32, "−", [this, i] { adjustLayerSetting(i, -1); });
        text(*root, w - 228, y + 10, values[i], 12, ink, 158);
        button(w - 62, y, 32, "+", [this, i] { adjustLayerSetting(i, 1); });
      }
    }
    text(*root, left, h - 96, settingsStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { layerConfig = {}; editingBorder = false; settingsStatus = "Defaults restored. Save to keep them."; invalidate(); });
    button(w - 306, h - 60, 92, "Save", [this] { saveLayerSettings(false); });
    button(w - 204, h - 60, 174, busy ? "Selector open…" : "Save & try layer", [this] { saveLayerSettings(true); }, true);
  }
  std::vector<std::string> colorRoles() const {
    std::vector<std::string> roles;
    for (const auto& item : palette["colors"].items()) roles.push_back(item.key());
    if (palette.value("generator", "") == "hellwal")
      std::sort(roles.begin(), roles.end(), [](const auto& a, const auto& b) { return a.size() == b.size() ? a < b : a.size() < b.size(); });
    return roles;
  }
  std::size_t colorPageSize() const { return 2 * static_cast<std::size_t>(std::clamp(static_cast<int>((window.height() - 414) / 52), 2, 12)); }
  void renderColors(float left, float area, float w, float h) {
    button(left, 80, 112, colorMode == "dark" ? "Dark palette" : "Light palette", [this] {
      colorMode = colorMode == "dark" ? "light" : "dark"; editingRole.clear();
      if (!palette.empty()) selectPaletteMode(palette, colorMode);
      invalidate();
    });
    button(left + 122, 80, area - 270, scheme, [this] {
      const std::vector<std::string> choices{"comfort", "classic", "neon", "monochrome"};
      auto it = std::find(choices.begin(), choices.end(), scheme);
      scheme = it == choices.end() || ++it == choices.end() ? choices.front() : *it; invalidate();
    });
    button(w - 168, 80, 138, "Generate", [this] { generateColors(); });
    text(*root, left, 138, filtered.empty() ? "Select a wallpaper in Local library to generate a palette." :
      "Generate from " + items[filtered[selected]].name, 12, muted, area);
    if (palette.empty()) {
      text(*root, left, 210, "Give your desktop a colour story.", 24, ink, area);
      text(*root, left, 258, "Generate a palette, edit its roles, then apply your Hellwal templates.", 14, muted, area);
    } else {
      const auto roles = colorRoles();
      const auto count = colorPageSize();
      if (rolePage >= roles.size()) rolePage = 0;
      const float cell = (area - 16) / 2;
      for (std::size_t i = 0; i < std::min(count, roles.size() - rolePage); ++i) {
        const auto role = roles[rolePage + i];
        const auto hex = palette["colors"][role][colorMode]["color"].get<std::string>();
        const float x = left + (i % 2) * (cell + 16), y = 174 + (i / 2) * 52;
        rect(*root, x, y, cell, 44, role == editingRole ? rgbHex(0x343b44) : rgbHex(0x20252c), 8);
        rect(*root, x + 10, y + 8, 28, 28, rgbHex(std::stoul(hex.substr(1), nullptr, 16)), 6);
        std::string label = role; std::replace(label.begin(), label.end(), '_', ' ');
        text(*root, x + 48, y + 4, label, 12, ink, cell - 58);
        text(*root, x + 48, y + 24, hex, 10, muted, cell - 58);
        hits.push_back({x, y, cell, 44, [this, role, hex] {
          editingRole = role; hexDraft = hex; replaceHex = true; invalidate();
        }});
      }
      const float navigation = h - 234;
      text(*root, left, navigation + 10, std::to_string(rolePage + 1) + "–" +
        std::to_string(std::min(rolePage + count, roles.size())) + " of " + std::to_string(roles.size()) + " colour roles", 12, muted, area - 190);
      button(w - 210, navigation, 82, "←", [this, count] { rolePage = rolePage >= count ? rolePage - count : 0; invalidate(); });
      button(w - 118, navigation, 88, "→", [this, count] { if (rolePage + count < palette["colors"].size()) rolePage += count; invalidate(); });
      if (!editingRole.empty()) {
        rect(*root, left, h - 184, area, 60, rgbHex(0x20252c), 10);
        text(*root, left + 14, h - 176, editingRole + " · " + colorMode, 11, muted, area - 225);
        text(*root, left + 14, h - 154, hexDraft + "│", 18, ink, area - 225);
        button(w - 228, h - 174, 92, "Reset", [this] {
          if (generated.contains("colors") && generated["colors"].contains(editingRole)) {
            hexDraft = generated["colors"][editingRole][colorMode]["color"].get<std::string>();
            setPaletteRole(palette, editingRole, colorMode, hexDraft);
          }
          invalidate();
        });
        button(w - 128, h - 174, 98, "Update", [this] {
          try { setPaletteRole(palette, editingRole, colorMode, hexDraft); editingRole.clear(); status = "Colour updated. Save or apply to keep your edits."; }
          catch (const std::exception& e) { status = e.what(); }
          invalidate();
        }, true);
      } else {
        auto roleColor = [&](const char* role, unsigned fallback) {
          if (!palette["colors"].contains(role)) return rgbHex(fallback);
          return rgbHex(std::stoul(palette["colors"][role][colorMode]["color"].get<std::string>().substr(1), nullptr, 16));
        };
        rect(*root, left, h - 184, area, 60, roleColor("color0", 0x20252c), 10);
        text(*root, left + 16, h - 168, "A preview of your atmosphere", 17, roleColor("color15", 0xffffff), area - 150);
        rect(*root, w - 150, h - 170, 104, 32, roleColor("color4", 0xeac59b), 8);
        text(*root, w - 136, h - 164, "Make it yours", 11, roleColor("color0", 0x101319), 90);
      }
    }
    text(*root, left, h - 108, status, 12, muted, area);
    button(left, h - 78, 120, "Library", [this] { colors = false; invalidate(); });
    button(w - 346, h - 78, 160, "Save palette", [this] { saveColors(false); });
    button(w - 174, h - 78, 144, busy ? "Working…" : "Apply theme", [this] { saveColors(true); }, true);
  }

  void rebuild() {
    dirty = false; hits.clear(); controls.clear(); fadeNode = nullptr;
    window.setSceneRoot(nullptr);
    root = std::make_unique<RectNode>();
    const float w = window.width(), h = window.height(), left = 216, area = w - left - 30;
    root->setSize(w, h); root->setStyle({.fillMode = FillMode::None}); root->setClipChildren(true);
    const float opacity = appearance.opacity / 100;
    auto backdrop = [&](float x, float width, unsigned color) {
      auto fill = rgbHex(color); fill.a = opacity;
      auto* node = rect(*root, x, 0, width, h, fill);
      node->setStyle({.fill = fill, .noAa = true});
    };
    // Adjacent panels avoid stacking alpha: the sidebar and body have the same chosen opacity.
    backdrop(0, 188, 0x101319); backdrop(188, w - 188, 0x15191f);
    window.setOpaque(appearance.opacity == 100);
    rect(*root, 24, 26, 32, 32, accent, 10); text(*root, 34, 29, "P", 21, rgbHex(0x171a20));
    text(*root, 68, 30, "Papers", 23, ink);
    text(*root, 26, 100, "YOUR COLLECTION", 10, muted, 150);
    button(18, 128, 152, "Local library", [this] { localLibrary(); }, !about && !colors && !remote && !layerSettings);
    button(18, 174, 152, "Wallhaven", [this] { query.clear(); searchRemote(); }, remote && !colors && !layerSettings);
    button(18, 220, 152, "Folder…", [this] { beginPath(); });
    button(18, 266, 152, "Refresh", [this] { rescan(); });
    button(18, 312, 152, "Colours", [this] { theme(); }, colors);
    text(*root, 26, 358, "VIEW", 10, muted, 150);
    button(18, 380, 72, "Slices", [this] { layerSettings = editingBorder = false; grid = false; page = 0; invalidate(); }, !grid && !layerSettings);
    button(98, 380, 72, "Grid", [this] { layerSettings = editingBorder = false; grid = true; page = 0; invalidate(); }, grid && !layerSettings);
    button(18, 426, 152, "Settings", [this] { openLayerSettings(); }, layerSettings);
    if (h > 620) text(*root, 26, h - 112, "Your space, your colours.", 11, muted, 150);
    button(18, h - 72, 152, "About Papers", [this] { about = !about; colors = layerSettings = editingBorder = false; invalidate(); });
    text(*root, left, 27, "A different atmosphere.", 23, ink, area - 70);
    button(w - 58, 22, 34, "×", [this] { running = false; });
    if (layerSettings) {
      button(left, 78, 112, "Selector", [this] { appearanceTab = false; editingBorder = false; invalidate(); }, !appearanceTab);
      button(left + 122, 78, 142, "Appearance", [this] { appearanceTab = true; editingBorder = false; invalidate(); }, appearanceTab);
      if (appearanceTab) renderAppearance(left, area, w, h);
      else renderLayerSettings(left, area, w, h);
      window.setSceneRoot(root.get()); return;
    }
    if (colors) {
      renderColors(left, area, w, h); window.setSceneRoot(root.get()); return;
    }
    rect(*root, left, 80, area, 42, rgbHex(0x20252c), 10);
    text(*root, left + 16, 90, editingPath ? "Folder: " + pathDraft + "│" :
      (query.empty() ? (remote ? "Search Wallhaven… press Enter" : "Search your wallpapers…") : query) + (editingSearch ? "│" : ""), 14,
      (editingSearch || editingPath) ? ink : muted, area - 32);
    hits.push_back({left, 80, area, 42, [this] { if (!editingPath) editingSearch = true; invalidate(); }});
    text(*root, left, 140, scanning ? "Reading your collection…" : (remote ? "Wallhaven · page " + std::to_string(remotePage) : std::to_string(filtered.size()) + " wallpapers"), 12, muted);
    button(w - 334, 135, 174, output == "*" ? "All displays" : output, [this] { nextOutput(); });
    button(w - 150, 135, 120, "Fit: " + mode, [this] { nextMode(); });
    const float top = 194, bottom = h - 210, galleryHeight = std::max(100.0F, bottom - top);
    if (about) {
      text(*root, left + 24, top + 28, "Papers / native Wayland preview", 24, ink, area - 48);
      text(*root, left + 24, top + 90, "Inspired by skwd-wall, by liixini. MIT-licensed reference.", 15, muted, area - 48);
      text(*root, left + 24, top + 126, "Native UI components: Noctalia Authors, MIT.", 15, muted, area - 48);
      text(*root, left + 24, top + 162, "C++ · Wayland · EGL · no Qt or GTK", 15, accent, area - 48);
      text(*root, left + 24, top + 210, "Images, local video and edited Hellwal palettes. Scenes and online sources follow.", 13, muted, area - 48);
    } else if (filtered.empty()) {
      rect(*root, left, top, area, galleryHeight, rgbHex(0x1c2128), 14);
      text(*root, left + 30, top + 40, scanning ? "Finding your wallpapers" : (remote ? "Discover a different atmosphere." : "Make room for a new view."), 27, ink, area - 60);
      text(*root, left + 30, top + 102, (remote ? "Search Wallhaven above and press Enter." : "Choose a folder containing images or local videos."), 15, muted, area - 60);
      text(*root, left + 30, top + 144, (remote ? "Images are downloaded when you apply them or generate colours." : "Ctrl+L edits the folder. Ctrl+F searches the collection."), 13, muted, area - 60);
      text(*root, left + 30, top + 190, directory.string(), 12, accent, area - 60);
    } else {
      const std::size_t count = grid ? 6 : 5;
      if (page >= filtered.size()) page = 0;
      const auto visible = std::min(count, filtered.size() - page);
      if (grid) {
        const float cw = (area - 24) / 3, ch = (galleryHeight - 12) / 2;
        for (std::size_t i = 0; i < visible; ++i) {
          const auto index = page + i;
          const float x = left + (i % 3) * (cw + 12), y = top + (i / 3) * (ch + 12);
          const auto& item = items[filtered[index]];
          picture(*root, item, x, y, cw, ch, selected == index);
          text(*root, x + 14, y + ch - 35, item.name, 13, ink, cw - 28);
          hits.push_back({x, y, cw, ch, [this, index] { editingSearch = editingPath = false; select(index); }});
        }
      } else {
        const bool selectionVisible = selected >= page && selected < page + visible;
        const float unit = (area - 12 * (visible - 1)) / (visible + (selectionVisible ? 0.9F : 0));
        float x = left;
        for (std::size_t i = 0; i < visible; ++i) {
          const auto index = page + i;
          const bool chosen = index == selected;
          const float cw = unit * (chosen ? 1.9F : 1.0F);
          const float inset = chosen ? 0 : 14;
          const auto& item = items[filtered[index]];
          picture(*root, item, x, top + inset, cw, galleryHeight - 2 * inset, chosen);
          text(*root, x + 12, bottom - inset - 38, item.name, 13, ink, cw - 24);
          hits.push_back({x, top, cw, galleryHeight, [this, index] { editingSearch = editingPath = false; select(index); }});
          x += cw + 12;
        }
      }
      text(*root, left, h - 184, items[filtered[selected]].name, 21, ink, area - 200);
      const bool video = isVideo(items[filtered[selected]].path);
      if (video) {
        button(left, h - 158, 92, paused ? "Resume" : "Pause", [this] { paused = !paused; playback("pause", paused); });
        button(left + 100, h - 158, 92, mutedAudio ? "Unmute" : "Mute", [this] { mutedAudio = !mutedAudio; playback("mute", mutedAudio); });
        button(left + 200, h - 158, 110, "Vol " + std::to_string(volume), [this] { volume = volume >= 100 ? 0 : volume + 10; playback("volume", volume); });
      } else if (remote) {
        const auto source = items[filtered[selected]].source;
        button(left, h - 158, 146, "Source page", [this, source] { work([source] { spawn({"xdg-open", source}, true); return std::string("Opened the wallpaper source page."); }); });
        text(*root, left + 158, h - 146, "Downloads to " + (directory / "Wallhaven").string(), 11, muted, area - 400);
      } else text(*root, left, h - 154, items[filtered[selected]].path, 11, muted, area - 240);
      button(w - 210, h - 190, 82, "←", [this] { browsePage(false); });
      button(w - 118, h - 190, 88, "→", [this] { browsePage(true); });
    }
    text(*root, left, h - 108, status, 12, muted, area);
    text(*root, left, h - 47, "← → select    Enter apply    G switch view    Esc close", 10, muted, area - 340);
    button(w - 346, h - 78, 160, "Edit colours", [this] { theme(); });
    button(w - 174, h - 78, 144, busy ? "Working…" : remote ? "Download + set" : "Set wallpaper", [this] { apply(); }, true);
    window.setSceneRoot(root.get());
    runtime.textures.trimUnused(48);
  }
};
}

int main(int argc, char** argv) {
  try {
    papers::fs::path directory;
    bool layer = false, settings = false;
    std::string output;
    const std::string help = "Usage: papers [--layer | --settings] [--directory PATH] [--output NAME]\n"
      "Layer mode: hover/arrows/wheel browse; Enter or click applies and closes; Escape cancels.\n"
      "Window mode: Ctrl+L changes folder; Ctrl+F searches; F2 selector settings; F3 appearance.\n";
    for (int i = 1; i < argc; ++i) {
      const std::string option = argv[i];
      if (option == "--help") { std::cout << help; return 0; }
      if (option == "--layer") layer = true;
      else if (option == "--settings") settings = true;
      else if (option == "--directory" && i + 1 < argc) directory = papers::fs::absolute(argv[++i]);
      else if (option == "--output" && i + 1 < argc) output = argv[++i];
      else throw std::runtime_error(help);
    }
    if (layer && settings) throw std::runtime_error("Choose --layer or --settings");
    if (layer) {
      papers::runSlices(directory, output, [](const auto& path, const auto& target, const auto& alive) {
        papers::applyWallpaper(path, target, "cover", alive);
      });
      return 0;
    }
    if (!output.empty()) throw std::runtime_error("--output is used with --layer");
    if (directory.empty()) {
      directory = papers::defaultLibrary();
      try { const auto config = papers::loadLayerConfig(); if (!config.directory.empty()) directory = config.directory; } catch (...) {}
    }
    papers::Picker picker(directory, settings); picker.run(); return 0;
  } catch (const std::exception& e) { std::cerr << "papers: " << e.what() << '\n'; return 1; }
}
