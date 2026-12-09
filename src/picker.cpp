#include "runtime.h"
#include "ipc.h"
#include "theme.h"
#include "theme_targets.h"
#include "online.h"
#include "slices.h"
#include "layer_config.h"
#include "appearance.h"
#include "glass.h"
#include "compositor_blur.h"
#include "transition.h"
#include "gallery.h"
#include "core/timer_manager.h"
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
#include <wayland-client-protocol.h>
#include <thread>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

extern char** environ;
namespace ballpaper {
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
                    const std::atomic_bool& alive, const std::string& picker = {}, bool present = true) {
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
  const auto queued = request({{"command", "apply"}, {"path", path}, {"output", output}, {"mode", mode}, {"picker",picker}, {"present",present}});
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

class Picker {
public:
  explicit Picker(fs::path directory, bool settings = false, bool appearanceSettings = false, bool effectSettings = false, std::string initialView = {}, bool windowed = false) : directory(std::move(directory)), window(runtime.connection) {
    try { layerConfig = loadLayerConfig(); } catch (const std::exception& e) { settingsStatus = e.what(); }
    layerSettings = settings || appearanceSettings || effectSettings; appearanceTab = appearanceSettings; effectsTab = effectSettings;
    if(layerSettings && !initialView.empty())layerConfig.view=initialView;
    try { appearance = savedAppearance = loadAppearance(); } catch (const std::exception& e) { appearanceStatus = e.what(); }
    try { transition = savedTransition = loadTransitionConfig(); } catch (const std::exception& e) { effectsStatus = e.what(); }
    preview.changed = [this] {
      if (previewNode) preview.paint(*previewNode);
      window.requestRedraw();
      if (effectsActive() && preview.animating() && (previewPlaying || previewStepping)) window.requestFrameTick();
      if (!preview.animating()) { previewStepping = false; runtime.textures.trimUnused(4); schedulePreview(); }
    };
    runtime.connection.extension<CompositorBlur>().changed = [this] { invalidate(); };
    window.setRenderContext(&runtime.renderer);
    window.setConfigureCallback([this](auto, auto) { invalidate(); });
    window.setScaleChangedCallback([this](float) { invalidate(); });
    window.setClosedCallback([this] { running = false; });
    window.setPrepareFrameCallback([this](bool, bool) {
      if (dirty) rebuild();
      if (root) root->layout(window.renderTarget().renderer());
      updateCompositorBlur();
    });
    window.setFrameTickCallback([this](float dt) {
      if (galleryActive() && gallery.advance(dt)) {
        if(galleryNode)galleryNode->markPaintDirty();
        window.requestRedraw();
        if(gallery.moving())window.requestFrameTick();
      }
      if (effectsActive() && (previewPlaying || previewStepping)) preview.advance(dt);

    });
    runtime.connection.setPointerEventCallback([this](const PointerEvent& event) { pointer(event); });
    runtime.connection.setKeyboardEventCallback([this](const KeyboardEvent& event) { keyboard(event); });
    runtime.connection.setOutputChangeCallback([this] { invalidate(); });
    if (!window.initialize(nullptr, {.width = 1160, .height = 760, .minWidth = 720, .minHeight = 540,
        .title = "Ballpaper", .appId = "ballpaper"})) throw std::runtime_error("Cannot create Ballpaper window");
    gallery.changed = [this] { if(galleryNode)galleryNode->markPaintDirty(); window.requestRedraw(); };
    try {
      auto path=layerConfigPath().parent_path()/"picker.json";
      auto value=initialView.empty() && fs::exists(path)?readState(path).value("view", "slices"):initialView;
      auto it=std::ranges::find(galleryIds,value);
      if(it!=galleryIds.end())gallery.setView(static_cast<GalleryView>(it-galleryIds.begin()));
    } catch(const std::exception& e) { std::cerr<<"ballpaper: "<<e.what()<<'\n'; }
    if(!windowed && !layerSettings)window.toggleFullscreen();
    rescan(); invalidate();
  }
  ~Picker() {
    gallery.changed = {}; galleryNode = nullptr;
    previewTimer.stop(); preview.changed = {}; preview.clear();
    runtime.connection.extension<CompositorBlur>().changed = {};
    runtime.connection.extension<CompositorBlur>().detach();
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
  TransitionConfig transition, savedTransition;
  Gallery gallery{runtime.textures};
  GalleryNode* galleryNode=nullptr;
  bool galleryRepeating=false;
  std::uint32_t galleryHeldKey=0;
  float hoverAnchorX=-1000,hoverAnchorY=-1000;
  TransitionPlayer preview{runtime.textures};
  TransitionNode* previewNode = nullptr;
  Timer previewTimer;
  std::vector<Item> previewItems;
  std::size_t previewIndex = 0;
  int previewDirection = 1;
  int effectPage = 0;
  bool effectsTab = false, previewPlaying = true, previewStepping = false, effectMenu = false;
  bool revealSettings = false;
  std::string effectsStatus = "Preview only · Save sets the effect for future wallpaper changes.", previewCaption;
  bool appearanceTab = false, pointerInside = false, pointerDown = false, draggingOpacity = false, draggingFrosting = false;
  std::string appearanceStatus = "Preview changes immediately. Save to keep them.";
  std::vector<std::future<void>> workers;
  bool running = true, dirty = true, busy = false, scanning = false, about = false;
  std::atomic_bool alive = true;
  std::size_t selected = 0;
  std::string query, pathDraft, status = "Choose an image to make it yours.", output = "*", mode = "cover";
  bool editingPath = false, editingSearch = false, colors = false, remote = false, replaceInput = false;
  int remotePage = 1, remoteLastPage = 1;
  Json palette = Json::object(), generated = Json::object();
  bool paletteDraft = false;
  std::string colorMode = "dark", scheme = "comfort", editingRole, hexDraft;
  ThemeSettings themeSettings;
  bool themeTargetsPage = false;
  bool replaceHex = false;
  LayerConfig layerConfig;
  bool layerSettings = false, editingBorder = false;
  int settingsRow = 0;
  ScrollInput gridWheel;
  std::string settingsStatus = "Save your style, then try the selector. Escape returns here.";
  std::size_t rolePage = 0;
  bool paused = false, mutedAudio = true;
  int volume = 50;
  float px = 0, py = 0;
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
        items = std::move(result); scanning = false; selected = 0;
        status = error.empty() ? "Choose an image to make it yours." : error;
        filter(); if (layerSettings && effectsTab) resetPreview(); invalidate();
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
    std::vector<Item> visible;visible.reserve(filtered.size());
    for(auto i:filtered)visible.push_back(items[i]);
    gallery.setItems(std::move(visible));gallery.select(selected,false);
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
        selected = 0; filter(); invalidate();
      });
      return std::string("Wallhaven · SFW results. Enter searches; applying downloads the original.");
    });
  }
  void select(std::size_t index) {
    if (index >= filtered.size()) return;
    if(index==selected && gallery.view!=GalleryView::Fan)return;
    selected = index; gallery.select(index); invalidate(); window.requestFrameTick();
  }
  void selectFromPointer(std::size_t index) {
    if(gallery.view!=GalleryView::Fan){select(index);return;}
    if(index>=filtered.size() || index==selected)return;
    selected=index;gallery.focus(index);invalidate();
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
    work([this, item, target, fit, picker=std::string(galleryIds[static_cast<int>(gallery.view)])] { const auto path = downloadWallhaven(item, &alive); applyWallpaper(path.string(), target, fit, alive,picker); return "Wallpaper applied. You can close the picker."; });
  }
  void theme() {
    layerSettings = editingBorder = false;
    about = false; colors = true; editingSearch = editingPath = false;
    themeTargetsPage = false;
    try { themeSettings = loadThemeSettings(); scheme = themeSettings.style; }
    catch (const std::exception& e) { status = e.what(); }
    if (!paletteDraft) {
      try {
        std::ifstream file(palettePath());
        if (file) { palette = Json::parse(file); validatePalette(palette); generated = palette; colorMode = palette.value("mode", "dark"); status = "Saved palette loaded. Select a role to edit its hex colour."; }
      } catch (...) { palette = Json::object(); }
      if (palette.empty()) generateColors(false);
    }
    invalidate();
  }
  void generateColors(bool draft = true) {
    if (filtered.empty() || busy) return;
    const auto item = items[filtered[selected]];
    const auto selectedScheme = scheme;
    work([this, item, selectedScheme, draft] {
      auto result = generatePalette(downloadWallhaven(item, &alive), selectedScheme, &alive);
      DeferredCall::callLater([this, draft, result = std::move(result)] mutable {
        if (!alive) return;
        palette = std::move(result); generated = palette; paletteDraft = draft; rolePage = 0; editingRole.clear();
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
    const auto targets = themeSettings.targets;
    const auto draft = paletteDraft;
    const auto mode = colorMode;
    work([this, data, targets, applyTemplates, draft, mode] {
      auto current = data;
      if (!draft) {
        // The daemon may have published a newer wallpaper palette while this window
        // stayed open. Only an explicit preview/edit should override that shared state.
        std::ifstream file(palettePath());
        if (file) { current = Json::parse(file); validatePalette(current); selectPaletteMode(current, mode); }
      }
      writeState(palettePath(), current);
      if (applyTemplates) applyThemeTargets(current, targets, &alive);
      DeferredCall::callLater([this, draft, current = std::move(current)] mutable {
        if (!alive) return;
        palette = std::move(current); if (!draft) generated = palette;
        paletteDraft = false; editingRole.clear(); invalidate();
      });
      return std::string(applyTemplates ? "Current palette applied to the selected theme targets." : "Palette saved in Ballpaper, including your edits.");
    });
  }
  void persistThemeSettings() {
    try {
      saveThemeSettings(themeSettings);
      status = themeSettings.followWallpaper && !themeSettings.targets.empty()
        ? "Saved. The next applied wallpaper will update your theme." : "Saved. Automatic theme updates are off.";
    }
    catch (const std::exception& e) { status = e.what(); }
    invalidate();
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
    if (event.type == PointerEvent::Type::Leave) { gallery.setHover({});if(galleryNode)galleryNode->markPaintDirty();window.requestRedraw(); pointerInside = pointerDown = draggingOpacity = draggingFrosting = false; updateControls(); }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) pointerInside = true;
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT) {
      pointerDown = event.pressed;
      if (!event.pressed) draggingOpacity = draggingFrosting = false;
      updateControls();
    }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      px = event.sx; py = event.sy; updateControls();
      if(galleryActive()) {
        auto hit=gallery.hit(px-24,py-178);
        if(gallery.view==GalleryView::Fan && event.type==PointerEvent::Type::Enter)hit.reset();
        gallery.setHover(hit);
        if(galleryNode)galleryNode->markPaintDirty();
        window.requestRedraw();
        if(hit && *hit!=selected && !editingPath && !editingSearch &&
            (gallery.view==GalleryView::Fan || (!gallery.moving() && std::hypot(px-hoverAnchorX,py-hoverAnchorY)>8))) {
          hoverAnchorX=px;hoverAnchorY=py;selectFromPointer(*hit);
        }
      }
      if (draggingOpacity) setOpacityFromPointer();
      if (draggingFrosting) setFrostingFromPointer();
      if (event.type == PointerEvent::Type::Enter) runtime.connection.setCursorShape(event.serial, 1);
    }
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT && event.pressed) {
      if (effectsActive() && effectMenu && !(px >= 216 && px < window.width() - 30 && py >= 196 && py < 476)) {
        effectMenu = false; invalidate(); return;
      }
      if (layerSettings && appearanceTab && py >= 194 && py <= 226 && px >= 216 && px <= window.width() - 30) {
        draggingOpacity = true; setOpacityFromPointer(); return;
      }
      if (layerSettings && appearanceTab && py >= 356 && py <= 388 && px >= 216 && px <= window.width() - 30) {
        draggingFrosting = true; setFrostingFromPointer(); return;
      }
      if (!galleryActive() && py < 58 && px > 180 && px < window.width() - 60) { window.beginMove(event.serial); return; }
      for (const auto& hit : hits) if (px >= hit.x && px < hit.x + hit.w && py >= hit.y && py < hit.y + hit.h) {
        auto action = hit.action; action(); return;
      }
      if(galleryActive()) {
        auto hit=gallery.hit(px-24,py-178);
        if(hit){editingPath=editingSearch=false;selectFromPointer(*hit);apply();return;}
      }
      editingPath = editingSearch = false;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && colors && !palette.empty()) {
      if (event.axisValue > 0 && rolePage + colorPageSize() < palette["colors"].size()) rolePage += colorPageSize();
      else if (event.axisValue < 0) rolePage = rolePage >= colorPageSize() ? rolePage - colorPageSize() : 0;
      invalidate(); return;
    }
    if(event.type==PointerEvent::Type::Axis && event.axisValue!=0 && layerSettings && !appearanceTab && !effectsTab && !editingBorder) {
      settingsRow=std::clamp(settingsRow+(event.axisValue>0?selectorPageSize():-selectorPageSize()),0,static_cast<int>(selectorRows().size())-1);
      invalidate();return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && galleryActive() && !filtered.empty()) {
      if(gallery.grid()) {
        if(event.axis!=0)return;
        hoverAnchorX=px;hoverAnchorY=py;
        const double lines=event.axisLines?event.axisLines:event.axisValue/((event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS)?40.0:15.0);
        const int rows=gridWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(rows){selected=gallery.scroll(rows);invalidate();window.requestFrameTick();}
      } else navigateGallery(event.axisValue>0?1:-1,true);
    }
  }

  void keyboard(const KeyboardEvent& event) {
    if(!event.pressed) {
      if(event.key==galleryHeldKey && galleryRepeating && galleryActive()) {
        selected=gallery.stopRepeating();invalidate();window.requestFrameTick();
      }
      galleryRepeating=false;galleryHeldKey=0;return;
    }
    if (event.preedit) return;
    if(event.sym==XKB_KEY_F11){window.toggleFullscreen();return;}
    if (event.sym == XKB_KEY_F2) { openLayerSettings(); return; }
    if (event.sym == XKB_KEY_F3) { openLayerSettings(); appearanceTab = true; invalidate(); return; }
    if (event.sym == XKB_KEY_F4) { openEffects(); return; }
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
      if (galleryActive() && gallery.preview) gallery.preview=false;
      else if (effectMenu) effectMenu = false;
      else if (editingBorder) editingBorder = false;
      else if (layerSettings && effectsTab && revealSettings) closeWindowReveal();
      else if (layerSettings) layerSettings = false;
      else if (!editingRole.empty()) editingRole.clear();
      else if (colors && themeTargetsPage) themeTargetsPage = false;
      else if (colors) colors = false;
      else if (about) about = false;
      else if (editingPath || editingSearch) { editingPath = editingSearch = false; }
      else running = false;
      invalidate(); return;
    }
    if (layerSettings) {
      if (effectsTab) {
        if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveEffects();
        else if (revealSettings) {
          if (event.sym == XKB_KEY_Up) adjustRevealStart(5);
          else if (event.sym == XKB_KEY_Down) adjustRevealStart(-5);
          else if (event.sym == XKB_KEY_Right) adjustRevealDuration(100);
          else if (event.sym == XKB_KEY_Left) adjustRevealDuration(-100);
        }
        else if (event.sym == XKB_KEY_space) togglePreview();
        else if (event.sym == XKB_KEY_Left) stepPreview(-1);
        else if (event.sym == XKB_KEY_Right) stepPreview(1);
        else if (event.sym == XKB_KEY_e) cycleEffect();
        else if (event.sym == XKB_KEY_d) cycleDirection();
        else if (event.sym == XKB_KEY_Up) adjustDuration(100);
        else if (event.sym == XKB_KEY_Down) adjustDuration(-100);
        return;
      }
      if (appearanceTab) {
        if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveAppAppearance();
        else if (event.sym == XKB_KEY_Return) saveAppAppearance();
        else if (event.sym == XKB_KEY_Left) changeOpacity(-5);
        else if (event.sym == XKB_KEY_Right) changeOpacity(5);
        else if (event.sym == XKB_KEY_Up) changeFrosting(5);
        else if (event.sym == XKB_KEY_Down) changeFrosting(-5);
        else if (event.sym == XKB_KEY_b) { appearance.wallpaperBackdrop = !appearance.wallpaperBackdrop; previewAppearance(); }
        else if (event.sym == XKB_KEY_Home) { appearance.opacity = 0; previewAppearance(); }
        else if (event.sym == XKB_KEY_End) { appearance.opacity = 100; previewAppearance(); }
        else if (event.sym == XKB_KEY_g) { appearance.glassButtons = !appearance.glassButtons; previewAppearance(); }
        invalidate(); return;
      }
      if (editingBorder) {
        if (event.sym == XKB_KEY_Return) {
          if (validHex(hexDraft)) { selectorBorderColor() = lower(hexDraft); editingBorder = false; settingsStatus = "Border colour updated. Save to keep it."; }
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
      else if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8) chooseSelectorLayout(event.sym-XKB_KEY_1);
      else if(event.sym==XKB_KEY_g) cycleSelectorLayout(1);
      else if(event.sym==XKB_KEY_Page_Down) settingsRow=std::min(static_cast<int>(selectorRows().size())-1,settingsRow+selectorPageSize());
      else if(event.sym==XKB_KEY_Page_Up) settingsRow=std::max(0,settingsRow-selectorPageSize());
      else if (event.sym == XKB_KEY_Up) settingsRow = (settingsRow + selectorRows().size()-1) % selectorRows().size();
      else if (event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab) settingsRow = (settingsRow + 1) % selectorRows().size();
      else if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Right) adjustLayerSetting(settingsRow, event.sym == XKB_KEY_Right ? 1 : -1);
      invalidate(); return;
    }
    if (colors && themeTargetsPage) {
      if (event.sym == XKB_KEY_Return) saveColors(true);
      return;
    }
    if (colors && (event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) { saveColors(false); return; }
    if (colors && !editingRole.empty()) {
      if (event.sym == XKB_KEY_Return) {
        try { setPaletteRole(palette, editingRole, colorMode, hexDraft); paletteDraft = true; status = "Colour updated. Save or apply the palette to keep it."; editingRole.clear(); }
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
    if(event.sym==XKB_KEY_space){gallery.preview=!gallery.preview;invalidate();return;}
    if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8){setGalleryView(static_cast<GalleryView>(event.sym-XKB_KEY_1));return;}
    if(event.sym==XKB_KEY_g || event.sym==XKB_KEY_Tab){setGalleryView(static_cast<GalleryView>((static_cast<int>(gallery.view)+1)%galleryIds.size()));return;}
    int step=0;
    const int columns=gallery.columns();
    if(event.sym==XKB_KEY_Left)step=-1;
    if(event.sym==XKB_KEY_Right)step=1;
    if(event.sym==XKB_KEY_Up)step=(gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex)?-columns:-1;
    if(event.sym==XKB_KEY_Down)step=(gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex)?columns:1;
    if(event.sym==XKB_KEY_Page_Up)step=-gallery.capacity();
    if(event.sym==XKB_KEY_Page_Down)step=gallery.capacity();
    if(step){galleryHeldKey=event.key;galleryRepeating=event.repeat;navigateGallery(step,event.repeat);}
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
  void button(float x, float y, float w, const std::string& label, std::function<void()> action, bool strong = false, float height = 38) {
    auto node = std::make_unique<GlassNode>();
    node->setPosition(x, y); node->setSize(w, height);
    auto* body = node.get(); root->addChild(std::move(node));
    const bool hovered = pointerInside && px >= x && px < x + w && py >= y && py < y + height;
    controls.push_back({body, strong, hovered, hovered && pointerDown, label == "×"});
    styleGlass(controls.back(), appearance.glassButtons, appearance.frosting);
    const float padding = std::min(14.0F, w * 0.1F);
    const float labelWidth = w - padding * 2;
    const auto metrics = window.renderTarget().renderer().measureText(label, 13, {}, labelWidth, 1);
    auto caption = std::make_unique<TextNode>();
    // TextNode's position is a baseline, not the top-left of its visible glyphs.
    caption->setPosition(x + (w - metrics.inkRight - metrics.inkLeft) / 2,
                         y + (height - metrics.inkTop - metrics.inkBottom) / 2);
    caption->setSize(labelWidth, 21); caption->setText(label); caption->setFontSize(13);
    caption->setMaxWidth(labelWidth); caption->setMaxLines(1);
    caption->setColor(strong && !appearance.glassButtons ? rgbHex(0x202226) : ink);
    root->addChild(std::move(caption));
    hits.push_back({x, y, w, height, std::move(action)});
  }
  void updateCompositorBlur() {
    std::vector<BlurBox> boxes;
    if (appearance.glassButtons && !appearance.wallpaperBackdrop && appearance.frosting > 0) {
      for (const auto& c : controls) {
        const auto* n = c.body;
        // Surface-local integer scanlines follow the same 10px corners as GlassNode.
        const int height = static_cast<int>(n->height()), width = static_cast<int>(n->width());
        const float radius = std::min({10.0F, width / 2.0F, height / 2.0F});
        for (int row = 0; row < height; ++row) {
          const float edge = std::max(radius - (row + .5F), row + .5F - (height - radius));
          const int inset = edge > 0 ? static_cast<int>(std::ceil(radius - std::sqrt(std::max(0.0F, radius * radius - edge * edge)))) : 0;
          if (width > inset * 2) boxes.push_back({static_cast<int>(n->x()) + inset, static_cast<int>(n->y()) + row, width - inset * 2, 1});
        }
      }
    }
    runtime.connection.extension<CompositorBlur>().apply(window.wlSurface(), boxes);
  }
  void updateControls() {
    bool changed = false;
    for (auto& control : controls) {
      const auto* node = control.body;
      const bool hovered = pointerInside && px >= node->x() && px < node->x() + node->width()
        && py >= node->y() && py < node->y() + node->height();
      const bool pressed = hovered && pointerDown;
      if (hovered == control.hovered && pressed == control.pressed) continue;
      control.hovered = hovered; control.pressed = pressed; styleGlass(control, appearance.glassButtons, appearance.frosting); changed = true;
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
  void changeFrosting(float delta) { appearance.frosting = std::clamp(appearance.frosting + delta, 0.0F, 100.0F); previewAppearance(); }
  void setFrostingFromPointer() {
    appearance.frosting = std::round(std::clamp((px - 216) / (window.width() - 246), 0.0F, 1.0F) * 100);
    previewAppearance();
  }
  void saveAppAppearance() {
    try { saveAppearance(appearance); savedAppearance = appearance; appearanceStatus = "Appearance saved."; }
    catch (const std::exception& e) { appearanceStatus = e.what(); }
    invalidate();
  }
  bool effectsActive() const { return layerSettings && effectsTab && !revealSettings; }
  void schedulePreview() {
    if (!effectsActive() || !previewPlaying || preview.animating() || preview.loading() || previewItems.size() < 2 || previewTimer.active()) return;
    previewTimer.start(std::chrono::milliseconds(transition.interval), [this] { if (effectsActive() && previewPlaying) stepPreview(1); });
  }
  void loadPreview() {
    previewTimer.stop();
    if (previewItems.empty()) { previewCaption = "Choose a folder containing images to preview transitions."; invalidate(); return; }
    const auto item = previewItems[previewIndex];
    previewCaption = "Loading " + item.name + "…";
    preview.load(item.path, "cover", transition, 1280, [this, item](bool ok) {
      if (ok) {
        previewCaption = std::to_string(previewIndex + 1) + " / " + std::to_string(previewItems.size()) + " · " + item.name;
      } else {
        effectsStatus = "Skipped unreadable image: " + item.name;
        previewItems.erase(previewItems.begin() + previewIndex);
        if (!previewItems.empty()) previewIndex = (previewIndex + previewItems.size() - (previewDirection < 0 ? 1 : 0)) % previewItems.size();
        else previewIndex = 0;
        previewCaption = previewItems.empty() ? "No readable images in this folder." : "Loading next image…";
        // Cached failures can complete synchronously; continue on the next event turn.
        DeferredCall::callLater([this] { if (alive && effectsActive() && !previewItems.empty()) loadPreview(); });
      }
      invalidate();
    });
    invalidate();
  }
  void resetPreview() {
    previewTimer.stop(); preview.clear(); previewItems.clear(); previewIndex = 0; previewDirection = 1;
    const auto chosen = selected < filtered.size() ? items[filtered[selected]].path : std::string{};
    for (auto index : filtered) {
      const auto& item = items[index];
      if (!isVideo(item.path) && item.url.empty()) {
        if (item.path == chosen) previewIndex = previewItems.size();
        previewItems.push_back(item);
      }
    }
    loadPreview();
  }
  void openEffects() {
    openLayerSettings(); effectsTab = true; revealSettings = false;
    if (remote) { remote = false; query.clear(); rescan(); }
    else if (!scanning) resetPreview();
    invalidate();
  }
  void stepPreview(int direction) {
    if (previewItems.size() < 2) return;
    previewStepping = true; previewDirection = direction;
    previewIndex = (previewIndex + previewItems.size() + direction) % previewItems.size();
    loadPreview();
  }
  void togglePreview() {
    previewPlaying = !previewPlaying; previewStepping = false;
    if (!previewPlaying) previewTimer.stop();
    else if (preview.animating()) { window.requestRedraw(); window.requestFrameTick(); }
    else schedulePreview();
    invalidate();
  }
  void changeEffectSettings(bool demonstrate = false) {
    effectsStatus = "Preview updated · Save to use these settings on the desktop.";
    previewTimer.stop(); preview.configure(transition);
    if (demonstrate && previewPlaying && !preview.animating() && !preview.loading()) stepPreview(1);
    else schedulePreview();
    invalidate();
  }
  void chooseEffect(std::size_t index) {
    const bool wasPreset = isStudioTransition(transition.effect) || communityTransitionIndex(transition.effect) >= 0;
    const auto effect = transitionEffects.at(index);
    if (effect != transition.effect) {
      if (isStudioTransition(effect)) transition.duration = studioDuration(effect);
      else if (communityTransitionIndex(effect) >= 0) {
        transition.duration = communityDuration(effect);
        transition.direction = defaultTransitionDirection(effect);
      }
      else if (wasPreset) transition.duration = 300;
    }
    transition.effect = effect; effectMenu = false; changeEffectSettings(true);
  }
  void cycleEffect(int direction = 1) {
    auto i = std::ranges::find(transitionEffects, transition.effect) - transitionEffects.begin();
    chooseEffect((i + transitionEffects.size() + direction) % transitionEffects.size());
  }
  void cycleDirection() {
    const auto motion = transitionMotion(transition.effect);
    if (motion == TransitionMotion::Fixed || motion == TransitionMotion::Falling) return;
    if (motion == TransitionMotion::Vertical) {
      transition.direction = transition.direction == "up" ? "down" : "up";
      changeEffectSettings(true); return;
    }
    auto i = std::ranges::find(transitionDirections, transition.direction) - transitionDirections.begin();
    transition.direction = transitionDirections[(i + 1) % transitionDirections.size()]; changeEffectSettings(true);
  }
  void adjustDuration(int delta) { transition.duration = std::clamp(transition.duration + delta, 100, 5000); changeEffectSettings(); }
  void adjustInterval(int delta) { transition.interval = std::clamp(transition.interval + delta, 500, 30000); changeEffectSettings(); }
  void adjustRevealStart(int delta) {
    transition.revealStart = std::clamp(transition.revealStart + delta, 0, 100);
    effectsStatus = "Save to use this timing for wallpaper changes."; invalidate();
  }
  void adjustRevealDuration(int delta) {
    transition.revealDuration = std::clamp(transition.revealDuration + delta, 100, 5000);
    effectsStatus = "Save to use this timing for wallpaper changes."; invalidate();
  }
  void closeWindowReveal() {
    revealSettings = false; schedulePreview();
    if (preview.animating() && (previewPlaying || previewStepping)) window.requestFrameTick();
    invalidate();
  }
  void saveEffects() {
    transition.direction = effectiveTransitionDirection(transition.effect, transition.direction);
    try { saveTransitionConfig(transition); savedTransition = transition; effectsStatus = "Saved · Used by the app, slicer and command-line wallpaper changes."; }
    catch (const std::exception& e) { effectsStatus = e.what(); }
    invalidate();
  }
  void renderEffects(float left, float area, float w, float h) {
    if (revealSettings) { renderWindowReveal(left, area, w, h); return; }
    text(*root, left, 123, scanning ? "Reading your library…" : "Your library · preview only", 12, muted, area - 170);
    button(w - 184, 116, 154, "Window reveal…", [this] { revealSettings = true; effectMenu = false; previewTimer.stop(); invalidate(); }, false, 28);
    const auto index = std::ranges::find(transitionEffects, transition.effect) - transitionEffects.begin();
    button(left, 150, area - 88, std::string(transitionLabels.at(index)) + "  ▾", [this, index] { effectPage = index < 8 ? 0 : 1 + (index - 8) / 10; effectMenu = !effectMenu; invalidate(); }, true);
    button(w - 110, 150, 36, "←", [this] { cycleEffect(-1); });
    button(w - 66, 150, 36, "→", [this] { cycleEffect(1); });
    button(left, 196, 128, transitionMotion(transition.effect) == TransitionMotion::Fixed ? "Fixed motion" : transitionMotion(transition.effect) == TransitionMotion::Falling ? "Falls down" : transition.effect == "vampire-blood-wash" ? (transition.direction == "up" ? "Up-right" : "Down-right") : "Direction: " + transition.direction, [this] { cycleDirection(); });
    text(*root, left + 142, 207, "Duration", 13, ink, area - 374);
    button(w - 228, 196, 34, "−", [this] { adjustDuration(-100); });
    text(*root, w - 184, 207, std::to_string(transition.duration) + " ms", 13, ink, 110);
    button(w - 64, 196, 34, "+", [this] { adjustDuration(100); });
    text(*root, left, 253, "Hold each image", 13, ink, area - 220);
    button(w - 228, 242, 34, "−", [this] { adjustInterval(-500); });
    text(*root, w - 184, 253, std::to_string(transition.interval / 1000) + (transition.interval % 1000 ? ".5 s" : ".0 s"), 13, ink, 110);
    button(w - 64, 242, 34, "+", [this] { adjustInterval(500); });
    const float previewHeight = std::max(64.0F, h - 472);
    rect(*root, left, 288, area, previewHeight, rgbHex(0x101218));
    auto node = std::make_unique<TransitionNode>(); previewNode = node.get();
    node->setPosition(left, 288); node->setSize(area, previewHeight); preview.paint(*node); root->addChild(std::move(node));
    text(*root, left, h - 178, previewCaption, 12, muted, area);
    button(left, h - 148, 90, "Previous", [this] { stepPreview(-1); });
    button(left + 98, h - 148, 100, previewPlaying ? "Pause" : "Play", [this] { togglePreview(); }, previewPlaying);
    button(left + 206, h - 148, 90, "Next", [this] { stepPreview(1); });
    text(*root, left + 310, h - 137, "← → browse · Space pause", 10, muted, area - 310);
    text(*root, left, h - 96, effectsStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { transition = {}; changeEffectSettings(); });
    button(w - 278, h - 60, 100, "Revert", [this] { transition = savedTransition; changeEffectSettings(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveEffects(); }, true);
    if (effectMenu) {
      rect(*root, left, 196, area, 280, rgbHex(0x20252c), 10);
      const auto first = hits.size();
      const float column = (area - 24) / 2;
      const std::size_t start = effectPage == 0 ? 0 : 8 + (effectPage - 1) * 10;
      const auto end = std::min(transitionEffects.size(), start + (effectPage == 0 ? 8 : 10));
      for (std::size_t i = start; i < end; ++i) {
        const auto slot = i - start;
        const float x = left + 8 + (slot < 5 ? 0 : column + 8), y = 204 + (slot % 5) * 44;
        button(x, y, column, std::string(transitionLabels[i]), [this, i] { chooseEffect(i); }, transition.effect == transitionEffects[i]);
      }
      button(left + 8, 434, 36, "←", [this] { effectPage = (effectPage + 3) % 4; invalidate(); });
      text(*root, left + 54, 445, effectPage == 0 ? "Basic & Studio" : "Community · " + std::to_string(effectPage) + "/3", 12, ink, area - 108);
      button(w - 74, 434, 36, "→", [this] { effectPage = (effectPage + 1) % 4; invalidate(); });
      // The popup is painted last; its hits must also precede the controls underneath.
      std::rotate(hits.begin(), hits.begin() + first, hits.end());
    }
  }
  void renderWindowReveal(float left, float area, float w, float h) {
    text(*root, left, 123, "Wallpaper effects and window fade timing", 12, muted, area);
    button(left, 150, 180, "← Effect preview", [this] { closeWindowReveal(); });
    text(*root, left, 207, "Reveal starts", 14, ink, area - 220);
    button(w - 228, 196, 34, "−", [this] { adjustRevealStart(-5); });
    text(*root, w - 184, 207, std::to_string(transition.revealStart) + "%", 14, ink, 110);
    button(w - 64, 196, 34, "+", [this] { adjustRevealStart(5); });
    text(*root, left, 247, "Old-to-new effect: 0% starts · 100% finishes", 12, muted, area);
    text(*root, left, 299, "Fade duration", 14, ink, area - 220);
    button(w - 228, 288, 34, "−", [this] { adjustRevealDuration(-100); });
    text(*root, w - 184, 299, std::to_string(transition.revealDuration) + " ms", 14, ink, 110);
    button(w - 64, 288, 34, "+", [this] { adjustRevealDuration(100); });
    text(*root, left, 339, "Longer fades bring your windows back more gently.", 12, muted, area);
    text(*root, left, 367, "Layer pickers begin fading after expanding to fullscreen.", 12, muted, area);
    text(*root, left, 401, "↑ ↓ start · ← → duration · Ctrl+S saves", 11, muted, area);
    text(*root, left, h - 96, effectsStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] {
      transition.revealStart = TransitionConfig{}.revealStart; transition.revealDuration = TransitionConfig{}.revealDuration;
      effectsStatus = "Default window timing restored · Save to keep it."; invalidate();
    });
    button(w - 278, h - 60, 100, "Revert", [this] {
      transition.revealStart = savedTransition.revealStart; transition.revealDuration = savedTransition.revealDuration;
      effectsStatus = "Saved window timing restored."; invalidate();
    });
    button(w - 168, h - 60, 138, "Save", [this] { saveEffects(); }, true);
  }
  void renderAppearance(float left, float area, float w, float h) {
    text(*root, left, 123, appearance.wallpaperBackdrop ? "Glass bends and frosts the selected wallpaper." : runtime.connection.extension<CompositorBlur>().supported() ? "Desktop blur available · strength follows compositor settings" : "Client blur unavailable · compositor rules may still provide blur", 12, muted, area);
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
    text(*root, left, 327, "Frosting", 14, ink, area - 230);
    button(w - 240, 316, 34, "−", [this] { changeFrosting(-5); });
    text(*root, w - 188, 327, std::to_string(static_cast<int>(std::round(appearance.frosting))) + "%", 14, ink, 100);
    button(w - 64, 316, 34, "+", [this] { changeFrosting(5); });
    rect(*root, left, 370, area, 4, rgbHex(0x444953), 2);
    rect(*root, left, 370, area * appearance.frosting / 100, 4, accent, 2);
    rect(*root, left + (area - 14) * appearance.frosting / 100, 365, 14, 14, ink, 7);
    text(*root, left, 407, "Backdrop", 14, ink, area - 230);
    button(w - 230, 396, 200, appearance.wallpaperBackdrop ? "Wallpaper" : "Desktop", [this] {
      appearance.wallpaperBackdrop = !appearance.wallpaperBackdrop; previewAppearance();
    }, appearance.wallpaperBackdrop);
    text(*root, left, h - 96, appearanceStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { appearance = {}; previewAppearance(); });
    button(w - 278, h - 60, 100, "Revert", [this] { appearance = savedAppearance; appearanceStatus = "Saved appearance restored."; invalidate(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveAppAppearance(); }, true);
  }
  void openLayerSettings() {
    appearanceTab = effectsTab = effectMenu = false;
    layerSettings = true; colors = about = editingPath = editingSearch = editingBorder = false;
    editingRole.clear(); invalidate();
  }
  int selectorIndex() const {return std::ranges::find(galleryIds,layerConfig.view)-galleryIds.begin();}
  std::string& selectorBorderColor() {return selectorIndex()==0?layerConfig.borderColor:layerConfig.layouts[selectorIndex()].borderColor;}
  void chooseSelectorLayout(int index) {
    layerConfig.view=galleryIds[index];settingsRow=0;editingBorder=false;
    settingsStatus=index==7?"Widths and reach are automatic. Gap 0 joins the slices.":"Editing "+std::string(galleryNames[index])+" only. Save to keep changes.";invalidate();
  }
  void cycleSelectorLayout(int direction) {chooseSelectorLayout((selectorIndex()+direction+static_cast<int>(galleryIds.size()))%galleryIds.size());}
  int selectorPageSize() const {return std::clamp(static_cast<int>((window.height()-320)/42),4,12);}
  struct SelectorRow {std::string label,value;bool color=false;std::function<void(int)> adjust;};
  std::vector<SelectorRow> selectorRows() {
    std::vector<SelectorRow> rows;
    auto add=[&](std::string label,float& value,float low,float high,float step,std::string unit) {
      rows.push_back({label,std::to_string(static_cast<int>(std::round(value)))+unit,false,
        [p=&value,low,high,step](int direction){*p=std::clamp(*p+direction*step,low,high);}});
    };
    const int index=selectorIndex();auto& s=layerConfig.layouts[index];
    if(index==0) {
      add("Band height",layerConfig.height,10,100,5,"%");add("Band position",layerConfig.position,0,100,5,"% from top");
      add("Gap between slices",layerConfig.gap,0,80,2," px");add("Slice angle",layerConfig.angle,-35,35,2," degrees");
      add("Corner radius",layerConfig.radius,0,80,4," px");add("Border width",layerConfig.borderWidth,0,12,1," px");
    } else {
      add("Band height",s.height,10,100,5,"%");add("Band position",s.position,0,100,5,"% from top");
      if(index==7) {
        add("Spread",s.fanSpread,30,360,15," degrees");
        rows.push_back({"Wallpaper count",std::to_string(s.fanCount),false,[p=&s.fanCount](int d){*p=std::clamp(*p+d,3,24);}});
        add("Gap",s.fanGap,0,80,2," px");
        rows.push_back({"Screen edge",s.edge,false,[p=&s](int d){
          const std::array<std::string,4> edges{"bottom","left","top","right"};
          p->edge=edges[(std::ranges::find(edges,p->edge)-edges.begin()+d+4)%4];
          const auto x=p->fanX,y=p->fanY;
          p->fanX=d>0?100-y:y;p->fanY=d>0?x:100-x;
        }});
        auto distance=[&](std::string label,float& coordinate,bool opposite){
          rows.push_back({label,std::to_string(static_cast<int>(std::round(opposite?100-coordinate:coordinate)))+"%",false,
            [p=&coordinate,opposite](int d){*p=std::clamp(*p+(opposite?-d:d)*5,-100.F,200.F);}});
        };
        distance("Distance from top",s.fanY,false);distance("Distance from bottom",s.fanY,true);
        distance("Distance from left",s.fanX,false);distance("Distance from right",s.fanX,true);
        add("Centre opening",s.fanOpening,0,50,2,"%");
      } else if(index==2 || index==3) {
        rows.push_back({"Columns",std::to_string(s.columns),false,[p=&s.columns](int d){*p=std::clamp(*p+d,2,10);}});
        rows.push_back({"Rows",std::to_string(s.rows),false,[p=&s.rows](int d){*p=std::clamp(*p+d,2,8);}});
        add("Cell gap",s.gap,0,160,2," px");
      } else {
        add("Card width",s.cardWidth,10,90,2,"%");add("Card height",s.cardHeight,10,100,2,"%");
        if(index!=4)add("Card spacing",s.gap,0,160,4," px");
        if(index==1) {
          add("Perspective angle",s.angle,0,75,2," degrees");add("Depth falloff",s.falloff,0,800,20," px");
        } else if(index==4) {
          add("Ring width",s.ringWidth,10,90,2,"%");add("Ring height",s.ringHeight,10,90,2,"%");
          add("Card tilt",s.angle,0,45,2," degrees");
        } else if(index==5) {
          add("Curve angle",s.angle,0,160,5," degrees");
          rows.push_back({"Screen edge",s.edge,false,[p=&s.edge](int d){
            const std::array<std::string,4> edges{"bottom","left","top","right"};
            *p=edges[(std::ranges::find(edges,*p)-edges.begin()+d+4)%4];
          }});
        } else add("Card tilt",s.angle,0,45,2," degrees");
      }
      if(index!=3 && index!=7)add("Corner radius",s.radius,0,80,4," px");
      add("Border width",s.borderWidth,0,12,1," px");
    }
    rows.push_back({"Border colour",editingBorder?hexDraft+"|":selectorBorderColor(),true,[this](int){
      editingBorder=true;hexDraft=selectorBorderColor();replaceHex=true;
    }});
    const auto effect=std::ranges::find(transitionEffects,s.transition);
    rows.push_back({"App transition",effect==transitionEffects.end()?"Global setting":std::string(transitionLabels[effect-transitionEffects.begin()]),false,[p=&s](int d){
      const auto it=std::ranges::find(transitionEffects,p->transition);
      int index=it==transitionEffects.end()?0:1+(it-transitionEffects.begin());index=(index+d+31)%31;
      p->transition=index?transitionEffects[index-1]:"global";
      p->transitionDirection=defaultTransitionDirection(p->transition);
      p->transitionDuration=isStudioTransition(p->transition)?studioDuration(p->transition):communityTransitionIndex(p->transition)>=0?communityDuration(p->transition):300;
    }});
    if(s.transition!="global") {
      rows.push_back({"Transition duration",std::to_string(s.transitionDuration)+" ms",false,[p=&s.transitionDuration](int d){*p=std::clamp(*p+d*100,100,5000);}});
      const auto motion=transitionMotion(s.transition);
      if(motion==TransitionMotion::Cardinal || motion==TransitionMotion::Vertical)
        rows.push_back({"Transition direction",std::string(effectiveTransitionDirection(s.transition,s.transitionDirection)),false,[p=&s,motion](int d){
          if(motion==TransitionMotion::Vertical)p->transitionDirection=p->transitionDirection=="up"?"down":"up";
          else p->transitionDirection=transitionDirections[(std::ranges::find(transitionDirections,p->transitionDirection)-transitionDirections.begin()+d+4)%4];
        }});
    }
    rows.push_back({"Departure effect",std::string(departureLabels[std::ranges::find(departureEffects,s.departureEffect)-departureEffects.begin()]),false,[p=&s](int d){
      const int count=departureEffects.size();
      const int index=std::ranges::find(departureEffects,p->departureEffect)-departureEffects.begin();
      p->departureEffect=departureEffects[(index+d+count)%count];
    }});
    rows.push_back({"Departure duration",std::to_string(s.departureDuration)+" ms",false,[p=&s.departureDuration](int d){*p=std::clamp(*p+d*100,500,10000);}});
    rows.push_back({"Fullscreen hold",std::to_string(s.fullscreenHold)+" ms",false,[p=&s.fullscreenHold](int d){*p=std::clamp(*p+d*100,0,3000);}});
    return rows;
  }
  void adjustLayerSetting(int row,int direction) {
    auto rows=selectorRows();if(row<0 || row>=static_cast<int>(rows.size()))return;
    settingsRow=row;rows[row].adjust(direction);
    settingsStatus="Unsaved "+std::string(galleryNames[selectorIndex()])+" settings. Save or try the layer.";invalidate();
  }
  void resetSelector() {
    if(selectorIndex()==0) {
      LayerConfig defaults;layerConfig.layouts[0]=defaults.layouts[0];
      layerConfig.height=defaults.height;layerConfig.position=defaults.position;layerConfig.gap=defaults.gap;
      layerConfig.angle=defaults.angle;layerConfig.radius=defaults.radius;layerConfig.borderWidth=defaults.borderWidth;layerConfig.borderColor=defaults.borderColor;
    } else layerConfig.layouts[selectorIndex()]=defaultLayoutStyle(static_cast<GalleryView>(selectorIndex()));
    editingBorder=false;settingsRow=0;settingsStatus="This layout's defaults restored. Save to keep them.";invalidate();
  }
  void saveLayerSettings(bool preview) {
    if (busy) return;
    try {
      if (editingBorder) {
        if (!validHex(hexDraft)) throw std::runtime_error("Enter a border colour as #RRGGBB.");
        selectorBorderColor() = lower(hexDraft); editingBorder = false;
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
  void renderLayerSettings(float left,float area,float w,float h) {
    button(left,126,34,"←",[this]{cycleSelectorLayout(-1);});
    button(left+42,126,area-84,"Layout: "+std::string(galleryNames[selectorIndex()]),[this]{cycleSelectorLayout(1);},true);
    button(w-64,126,34,"→",[this]{cycleSelectorLayout(1);});
    auto rows=selectorRows();settingsRow=std::clamp(settingsRow,0,static_cast<int>(rows.size())-1);
    const int count=selectorPageSize(),first=settingsRow/count*count;
    for(int i=first;i<std::min(first+count,static_cast<int>(rows.size()));++i) {
      const auto& row=rows[i];const float y=174+(i-first)*42;
      text(*root,left,y+10,row.label,13,settingsRow==i?accent:ink,area-260);
      if(row.color) {
        rect(*root,w-246,y+7,24,24,rgbHex(std::stoul(selectorBorderColor().substr(1),nullptr,16)),4);
        button(w-212,y,182,row.value,[this,i]{adjustLayerSetting(i,1);},editingBorder);
      } else {
        button(w-270,y,32,"−",[this,i]{adjustLayerSetting(i,-1);});
        text(*root,w-228,y+10,row.value,12,ink,158);
        button(w-62,y,32,"+",[this,i]{adjustLayerSetting(i,1);});
      }
    }
    text(*root,left,h-132,"1–8/G layout · "+std::to_string(first+1)+"–"+std::to_string(std::min(first+count,static_cast<int>(rows.size())))+" of "+std::to_string(rows.size()),11,muted,area-110);
    text(*root,left,h-108,"Departure controls affect layers; App transition affects the library.",11,muted,area);
    button(w-114,h-144,38,"↑",[this,count]{settingsRow=std::max(0,settingsRow-count);invalidate();});
    button(w-68,h-144,38,"↓",[this,count]{settingsRow=std::min(static_cast<int>(selectorRows().size())-1,settingsRow+count);invalidate();});
    text(*root,left,h-82,settingsStatus,12,muted,area);
    button(left,h-60,92,"Reset",[this]{resetSelector();});
    button(w-306,h-60,92,"Save",[this]{saveLayerSettings(false);});
    button(w-204,h-60,174,busy?"Selector open…":"Save & try layer",[this]{saveLayerSettings(true);},true);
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
    if (themeTargetsPage) {
      text(*root, left, 90, "Apply theme", 26, ink, area);
      text(*root, left, 136, "Choose where Ballpaper sends your palette.", 14, muted, area);
      const std::vector<std::pair<std::string, std::string>> targets{{"noctalia", "Noctalia"}, {"hellwal", "Hellwal templates"}};
      for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto [id, label] = targets[i];
        const bool enabled = std::ranges::find(themeSettings.targets, id) != themeSettings.targets.end();
        button(left, 178 + i * 48, area, label + (enabled ? ": On" : ": Off"), [this, id] {
          if (busy) return;
          auto& targets = themeSettings.targets;
          if (std::ranges::find(targets, id) == targets.end()) targets.push_back(id); else std::erase(targets, id);
          persistThemeSettings();
        }, enabled);
      }
      button(left, 282, area, std::string("Follow wallpaper changes: ") + (themeSettings.followWallpaper ? "On" : "Off"), [this] {
        if (busy) return;
        themeSettings.followWallpaper = !themeSettings.followWallpaper; persistThemeSettings();
      }, themeSettings.followWallpaper);
      button(left, 330, area, "Automatic palette style: " + themeSettings.style, [this] {
        if (busy) return;
        const std::vector<std::string> styles{"comfort", "classic", "neon", "monochrome"};
        auto it = std::ranges::find(styles, themeSettings.style);
        themeSettings.style = it == styles.end() || ++it == styles.end() ? styles.front() : *it;
        persistThemeSettings();
      });
      text(*root, left, 382, "Only applied wallpapers update the theme. Browsing never does.", 12, muted, area);
      text(*root, left, h - 108, status, 12, muted, area);
      button(left, h - 78, 160, "Back to palette", [this] { themeTargetsPage = false; invalidate(); });
      button(w - 174, h - 78, 144, busy ? "Working…" : "Apply now", [this] { saveColors(true); }, true);
      return;
    }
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
    text(*root, left, 138, !palette.empty() ? "Editing palette from " + fs::path(palette.value("wallpaper", "")).filename().string() :
      filtered.empty() ? "Select a wallpaper in Local library to generate a palette." : "Generate from " + items[filtered[selected]].name, 12, muted, area);
    if (palette.empty()) {
      text(*root, left, 210, "Give your desktop a colour story.", 24, ink, area);
      text(*root, left, 258, "Generate a palette, edit its roles, then choose your theme targets.", 14, muted, area);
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
            paletteDraft = true;
          }
          invalidate();
        });
        button(w - 128, h - 174, 98, "Update", [this] {
          try { setPaletteRole(palette, editingRole, colorMode, hexDraft); paletteDraft = true; editingRole.clear(); status = "Colour updated. Save or apply to keep your edits."; }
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
    button(w - 174, h - 78, 144, "Apply theme", [this] { themeTargetsPage = true; editingRole.clear(); invalidate(); }, true);
  }

  bool galleryActive() const { return !layerSettings && !colors && !about; }
  void setGalleryView(GalleryView view) {
    layerSettings = colors = about = editingBorder = false;
    gallery.preview = false; gallery.style=layerConfig.layouts[static_cast<int>(view)];gallery.setView(view); gallery.select(selected,false);
    try { writeState(layerConfigPath().parent_path()/"picker.json", {{"version",1},{"view",galleryIds[static_cast<int>(view)]}}); }
    catch(const std::exception& e) { status=e.what(); }
    invalidate();
  }
  void navigateGallery(int step,bool repeat=false) {
    if(filtered.empty())return;
    gallery.setHover({});
    std::size_t next;
    if(repeat)next=gallery.repeatTarget(step);
    else next=gallery.navigationTarget(step);
    select(next);
  }
  void renderGallery(float w,float h) {
    auto fill=rgbHex(0x101319);fill.a=appearance.opacity/100;
    rect(*root,0,0,w,h,fill);
    window.setOpaque(appearance.opacity==100);
    if(appearance.wallpaperBackdrop && !filtered.empty()) {
      auto image=std::make_unique<Image>();image->setSize(w,h);image->setFit(ImageFit::Cover);image->setOpacity(.22F*appearance.opacity/100);
      const auto& item=items[filtered[selected]];
      image->setSourceFile(window.renderTarget().renderer(),item.preview.empty()?item.path:item.preview,{.targetSize=800,.blurRadius=18});
      root->addChild(std::move(image));
    }
    gallery.style=layerConfig.layouts[static_cast<int>(gallery.view)];
    gallery.setSize(w-48,h-310,layerConfig.angle,window.effectiveBufferScale());
    auto canvas=std::make_unique<GalleryNode>(gallery);galleryNode=canvas.get();
    canvas->setPosition(24,178);canvas->setSize(w-48,h-310);root->addChild(std::move(canvas));
    if(filtered.empty()) {
      text(*root,44,h*.45F,scanning?"Reading your collection…":"Your next atmosphere starts here.",25,ink,w-88);
      text(*root,44,h*.45F+44,remote?"Search Wallhaven above and press Enter.":"Choose a folder with images or videos. Ctrl+L changes the folder.",14,muted,w-88);
    }
    text(*root,24,27,"Ballpaper",23,ink,132);
    button(162,22,82,"Library",[this]{localLibrary();},!remote);
    button(252,22,102,"Wallhaven",[this]{query.clear();searchRemote();},remote);
    button(362,22,92,"Folder…",[this]{beginPath();});
    button(w-240,22,114,"Settings",[this]{openLayerSettings();});
    button(w-118,22,44,window.fullscreen()?"↙":"↗",[this]{window.toggleFullscreen();});
    button(w-66,22,42,"×",[this]{running=false;});
    const float tab=(w-48-(galleryNames.size()-1)*6)/galleryNames.size();
    for(int i=0;i<static_cast<int>(galleryNames.size());++i)button(24+i*(tab+6),76,tab,std::string(galleryNames[i]),[this,i]{setGalleryView(static_cast<GalleryView>(i));},static_cast<int>(gallery.view)==i);
    const float searchWidth=w-370;
    rect(*root,24,128,searchWidth,36,rgbHex(0x20252c),10);
    text(*root,36,137,editingPath?"Folder: "+pathDraft+"│":(query.empty()?"Search your wallpapers…":query)+(editingSearch?"│":""),13,editingSearch||editingPath?ink:muted,searchWidth-24);
    hits.push_back({24,128,searchWidth,36,[this]{if(!editingPath)editingSearch=true;invalidate();}});
    button(w-338,126,174,output=="*"?"All displays":output,[this]{nextOutput();});
    button(w-156,126,132,"Fit: "+mode,[this]{nextMode();});
    if(!filtered.empty()) {
      const auto& item=items[filtered[selected]];
      const bool video=isVideo(item.path);
      text(*root,24,h-119,item.name,19,ink,video?w-370:w-48);
      if(video){
        button(w-324,h-122,92,paused?"Resume":"Pause",[this]{paused=!paused;playback("pause",paused);});
        button(w-224,h-122,92,mutedAudio?"Unmute":"Mute",[this]{mutedAudio=!mutedAudio;playback("mute",mutedAudio);});
        button(w-124,h-122,100,"Vol "+std::to_string(volume),[this]{volume=volume>=100?0:volume+10;playback("volume",volume);});
      }
      text(*root,24,h-88,std::to_string(selected+1)+" / "+std::to_string(filtered.size())+" · "+(isVideo(item.path)?"Video · poster preview":"Image")+" · "+status,11,muted,w-48);
    }
    button(24,h-64,36,"←",[this]{navigateGallery(-1);});
    button(68,h-64,36,"→",[this]{navigateGallery(1);});
    button(112,h-64,104,gallery.preview?"Back to view":"Preview",[this]{gallery.preview=!gallery.preview;invalidate();});
    if(remote) {
      button(224,h-64,100,"Page "+std::to_string(remotePage),[this]{searchRemote(remotePage<remoteLastPage?remotePage+1:1);});
    } else button(224,h-64,88,"Refresh",[this]{rescan();});
    button(w-302,h-64,126,"Colours",[this]{theme();});
    button(w-168,h-64,144,busy?"Working…":remote?"Download + set":"Set wallpaper",[this]{apply();},true);
    text(*root,24,h-20,"Hover / arrows browse · Click / Enter apply · Space preview · 1–8 / G view · F11 fullscreen",10,muted,w-48);
    window.setSceneRoot(root.get());
    if(gallery.moving())window.requestFrameTick();
  }

  void rebuild() {
    dirty = false; hits.clear(); controls.clear(); previewNode = nullptr; galleryNode=nullptr;
    if (!layerSettings || !effectsTab) { previewTimer.stop(); preview.clear(); }
    window.setSceneRoot(nullptr);
    root = std::make_unique<RectNode>();
    const float w = window.width(), h = window.height(), left = 216, area = w - left - 30;
    root->setSize(w, h); root->setStyle({.fillMode = FillMode::None}); root->setClipChildren(true);
    if(galleryActive()){renderGallery(w,h);return;}
    const float opacity = appearance.opacity / 100;
    bool hasWallpaper = false;
    if (appearance.wallpaperBackdrop && selected < filtered.size()) {
      const auto& item = items[filtered[selected]];
      const auto path = item.preview.empty() ? item.path : item.preview;
      if (!isVideo(path) && fs::exists(path)) {
        auto image = std::make_unique<Image>();
        image->setSize(w, h); image->setFit(ImageFit::Cover); image->setOpacity(opacity);
        const auto shade = rgba(21.0F/255, 25.0F/255, 31.0F/255, .45F);
        image->setScrim({.stops = {{{0, shade}, {.33F, shade}, {.66F, shade}, {1, shade}}}, .enabled = true});
        image->setSourceFile(window.renderTarget().renderer(), path, {.targetSize = 1920});
        root->addChild(std::move(image)); hasWallpaper = true;
      }
    }
    auto backdrop = [&](float x, float width, unsigned color) {
      auto fill = rgbHex(color); fill.a = opacity;
      auto* node = rect(*root, x, 0, width, h, fill);
      node->setStyle({.fill = fill, .noAa = true});
    };
    // Adjacent panels avoid stacking alpha: the sidebar and body have the same chosen opacity.
    if (!hasWallpaper) { backdrop(0, 188, 0x101319); backdrop(188, w - 188, 0x15191f); }
    window.setOpaque(appearance.opacity == 100 && !hasWallpaper);
    rect(*root, 24, 26, 32, 32, accent, 10); text(*root, 34, 29, "B", 21, rgbHex(0x171a20));
    text(*root, 68, 30, "Ballpaper", 23, ink);
    text(*root, 26, 100, "YOUR COLLECTION", 10, muted, 150);
    button(18, 128, 152, "Local library", [this] { localLibrary(); }, !about && !colors && !remote && !layerSettings);
    button(18, 174, 152, "Wallhaven", [this] { query.clear(); searchRemote(); }, remote && !colors && !layerSettings);
    button(18, 220, 152, "Folder…", [this] { beginPath(); });
    button(18, 266, 152, "Refresh", [this] { rescan(); });
    button(18, 312, 152, "Colours", [this] { theme(); }, colors);
    text(*root, 26, 358, "VIEW", 10, muted, 150);
    button(18, 380, 72, "Picker", [this] { layerSettings = colors = about = false; invalidate(); });
    button(98, 380, 72, "Wall", [this] { setGalleryView(GalleryView::Wall); });
    button(18, 426, 152, "Settings", [this] { openLayerSettings(); }, layerSettings);
    if (h > 620) text(*root, 26, h - 112, "Your space, your colours.", 11, muted, 150);
    button(18, h - 72, 152, "About Ballpaper", [this] { about = !about; colors = layerSettings = editingBorder = false; invalidate(); });
    text(*root, left, 27, "A different atmosphere.", 23, ink, area - 70);
    button(w - 58, 22, 34, "×", [this] { running = false; });
    if (layerSettings) {
      button(left, 78, 112, "Selector", [this] { appearanceTab = effectsTab = false; editingBorder = false; invalidate(); }, !appearanceTab && !effectsTab);
      button(left + 122, 78, 142, "Appearance", [this] { appearanceTab = true; effectsTab = false; editingBorder = false; invalidate(); }, appearanceTab);
      button(left + 274, 78, 112, "Effects", [this] { openEffects(); }, effectsTab);
      if (effectsTab) renderEffects(left, area, w, h);
      else if (appearanceTab) renderAppearance(left, area, w, h);
      else renderLayerSettings(left, area, w, h);
      window.setSceneRoot(root.get()); return;
    }
    if (colors) {
      renderColors(left, area, w, h); window.setSceneRoot(root.get()); return;
    }
    text(*root,left,160,"Ballpaper / native Wayland",25,ink,area);
    text(*root,left,212,"Inspired by skwd-wall, by liixini. MIT-licensed reference.",14,muted,area);
    text(*root,left,248,"Native UI components: Noctalia Authors, MIT.",14,muted,area);
    text(*root,left,284,"C++ · Wayland · EGL · no Qt or GTK",14,accent,area);
    text(*root,left,322,"Eight views. One library. Your atmosphere.",18,ink,area);
    button(left,h-70,140,"Back to library",[this]{about=false;invalidate();});
    window.setSceneRoot(root.get());
  }
};
}

int main(int argc, char** argv) {
  try {
    ballpaper::fs::path directory;
    bool layer = false, settings = false, appearanceSettings = false, effectSettings = false, windowed = false;
    std::string view;
    std::string output;
    const std::string help = "Usage: ballpaper [--layer | --settings | --appearance | --effects] [--directory PATH] [--output NAME] [--view MODE] [--windowed]\n"
      "Layer mode: --view MODE or 1–8/G chooses layout; hover/arrows/wheel browse; Enter/click applies; Escape cancels; F2 selector settings; F3 appearance; F4 effects.\n"
      "Picker: 1–8/G switches Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan; Space previews; F11 toggles fullscreen.\n"
      "Ctrl+L changes folder; Ctrl+F searches; F2 selector settings; F3 appearance; F4 effects.\n";
    for (int i = 1; i < argc; ++i) {
      const std::string option = argv[i];
      if(option=="--windowed"){windowed=true;continue;}
      if(option=="--view" && i+1<argc){view=argv[++i];if(view=="grid")view="wall";if(std::ranges::find(ballpaper::galleryIds,view)==ballpaper::galleryIds.end())throw std::runtime_error("Unknown picker view: "+view);continue;}
      if (option == "--help") { std::cout << help; return 0; }
      if (option == "--layer") layer = true;
      else if (option == "--settings") settings = true;
      else if (option == "--appearance") appearanceSettings = true;
      else if (option == "--effects") effectSettings = true;
      else if (option == "--directory" && i + 1 < argc) directory = ballpaper::fs::absolute(argv[++i]);
      else if (option == "--output" && i + 1 < argc) output = argv[++i];
      else throw std::runtime_error(help);
    }
    if (int(layer) + int(settings) + int(appearanceSettings) + int(effectSettings) > 1)
      throw std::runtime_error("Choose --layer, --settings, --appearance or --effects");
    if (layer) {
      const auto next = ballpaper::runSlices(directory, output, [](const auto& path, const auto& target, const auto& alive, const auto& picker, bool present) {
        ballpaper::applyWallpaper(path, target, "cover", alive,picker,present);
      }, view, &view);
      if (next == ballpaper::SelectorExit::Closed) return 0;
      // Release the exclusive layer before restarting in window mode. Native asset/renderer
      // services are process-wide and deliberately support only one initialization.
      const auto executable = ballpaper::fs::read_symlink("/proc/self/exe").string();
      std::vector<std::string> args{executable, next == ballpaper::SelectorExit::Effects ? "--effects" : next == ballpaper::SelectorExit::Appearance ? "--appearance" : "--settings"};
      args.insert(args.end(),{"--view",view});
      if (!directory.empty()) { args.push_back("--directory"); args.push_back(directory.string()); }
      std::vector<char*> command;
      for (auto& arg : args) command.push_back(arg.data());
      command.push_back(nullptr);
      execv(executable.c_str(), command.data());
      throw std::runtime_error("Could not open settings: " + std::string(std::strerror(errno)));
    }
    if (!output.empty()) throw std::runtime_error("--output is used with --layer");
    if (directory.empty()) {
      directory = ballpaper::defaultLibrary();
      try { const auto config = ballpaper::loadLayerConfig(); if (!config.directory.empty()) directory = config.directory; } catch (...) {}
    }
    ballpaper::Picker picker(directory, settings, appearanceSettings, effectSettings, view, windowed); picker.run(); return 0;
  } catch (const std::exception& e) { std::cerr << "ballpaper: " << e.what() << '\n'; return 1; }
}
