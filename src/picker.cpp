#include "runtime.h"
#include "ipc.h"
#include "theme.h"
#include "colour_picker.h"
#include "theme_targets.h"
#include "online.h"
#include "slices.h"
#include "layer_config.h"
#include "appearance.h"
#include "app_palette.h"
#include "decoder.h"
#include "glass.h"
#include "compositor_blur.h"
#include "transition.h"
#include "gallery.h"
#include "layout_editor.h"
#include "effect_library.h"
#include "custom_transition.h"
#include "transition_shaders.h"
#include "render/core/shader_program.h"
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
    if(layerSettings && !initialView.empty()){layerConfig.view=initialView;selectorLibrary=false;}
    savedLayerView=layerConfig.view;
    effectMenu=effectSettings;
    try{effectLibrary=loadEffectLibrary();}catch(const std::exception& e){effectsStatus=e.what();}
    try { appearance = savedAppearance = loadAppearance(); } catch (const std::exception& e) { appearanceStatus = e.what(); }
    try { transition = savedTransition = loadTransitionConfig(); } catch (const std::exception& e) { effectsStatus = e.what(); }
    sampleA.changed = sampleB.changed = [this]{invalidate();};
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
    window.setOutputChangedCallback([this](wl_output*) { desktopBackdrop.clear();updateAppBackdrop();refreshDesktopBackdrop();invalidate(); });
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
      if (layerSettings && effectsTab && effectMenu && !importingEffect && !hoveredEffect.empty()) {
        effectPhase=std::fmod(effectPhase+dt/1600.F,1.4F);
        for(auto& [id,node]:effectTileNodes)if(id==hoveredEffect){node->progress=std::min(effectPhase,1.F);node->markPaintDirty();}
        window.requestRedraw();window.requestFrameTick();
      }

    });
    runtime.connection.setPointerEventCallback([this](const PointerEvent& event) { pointer(event); });
    runtime.connection.setKeyboardEventCallback([this](const KeyboardEvent& event) { keyboard(event); });
    runtime.connection.setOutputChangeCallback([this] { invalidate(); });
    if (!window.initialize(nullptr, {.width = 1160, .height = 760, .minWidth = 720, .minHeight = 540,
        .title = "Ballpaper", .appId = "ballpaper"})) throw std::runtime_error("Cannot create Ballpaper window");
    gallery.changed = [this] { if(galleryNode)galleryNode->markPaintDirty(); window.requestRedraw(); };
    try {
      auto path=layerConfigPath().parent_path()/"picker.json";
      auto value = initialView;
      if (value.empty()) {
        value="wall";
        if(fs::exists(path)) {
          if(fs::file_size(path)>65536)throw std::runtime_error("Picker settings file is too large");
          std::ifstream input(path);const auto settings=Json::parse(input);
          if(settings.value("version",1)!=1)throw std::runtime_error("Unsupported picker settings version");
          value=settings.value("view","wall");
        }
      }
      auto it=std::ranges::find(galleryIds,value);
      if(it!=galleryIds.end())gallery.setView(static_cast<GalleryView>(it-galleryIds.begin()));
    } catch(const std::exception& e) { std::cerr<<"ballpaper: "<<e.what()<<'\n'; }
    if(!windowed && !layerSettings)window.toggleFullscreen();
    refreshAppColours();refreshBorderTheme();themeColourTimer.startRepeating(std::chrono::seconds(1),[this]{refreshAppColours();if(refreshBorderTheme()){if(galleryNode)galleryNode->markPaintDirty();invalidate();}});
    updateAppBackdrop();refreshDesktopBackdrop();
    backdropTimer.startRepeating(std::chrono::seconds(1),[this]{refreshDesktopBackdrop();});
    prepareEffectSamples(); rescan(); invalidate();
  }
  ~Picker() {
    themeColourTimer.stop();
    backdropTimer.stop();appBackdrop.clear();
    sampleA.changed=sampleB.changed={};sampleA.clear();sampleB.clear();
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
  std::vector<Hit> controlBounds;
  Node* scrollContent = nullptr;
  float pageScroll = 0, scrollTop = 0, scrollBottom = 0, scrollLimit = 0;
  bool draggingScroll = false, viewMenu = false;
  float scrollGrab = 0;
  std::string scrollPage;
  EffectLibrary effectLibrary;
  bool addingEffects=false, importingEffect=false, editingEffectSearch=false;
  std::string importDraft, importError, hoveredEffect, effectQuery;
  float effectPhase=0;
  struct EffectCardHit { Hit bounds; std::string id; };
  std::vector<EffectCardHit> effectCards;
  std::vector<std::pair<std::string,TransitionNode*>> effectTileNodes;
  TransitionPlayer sampleA{runtime.textures},sampleB{runtime.textures};
  bool selectorLibrary=true, selectorAdvanced=false, draggingPlacement=false;
  std::string savedLayerView;
  PlacementTool placementTool=PlacementTool::Move;
  Hit placementBounds{}, placementCanvas{};
  Appearance appearance, savedAppearance;
  AppPaletteFollower appColours;
  Color ink=rgbHex(0xf3f0e8), muted=rgbHex(0x999fa6), accent=rgbHex(0xeac59b);
  bool connectingNoctalia=false;
  std::string noctaliaConnectionStatus;
  TransitionPlayer appBackdrop{runtime.textures};
  Timer backdropTimer;
  std::string desktopBackdrop, loadedBackdrop, backdropError, backdropDraft;
  bool refreshingBackdrop=false, editingBackdrop=false, checkingBackdrop=false;
  bool hasBackdropImage=false;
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
  bool effectsTab = false, previewPlaying = true, previewStepping = false, effectMenu = false;
  bool libraryEffects = false, libraryReveal = false;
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
  Timer themeColourTimer;
  HsvColour borderHsv;
  std::string borderRoleDraft;
  float borderReturnScroll=0;
  int draggingColour=0;
  Hit colourPlane{}, hueStrip{};
  int settingsRow = 0;
  ScrollInput gridWheel, browseWheel;
  std::string settingsStatus = "Save your style, then try the selector. Escape returns here.";
  bool paused = false, mutedAudio = true;
  int volume = 50;
  float px = 0, py = 0;
  std::uint64_t scanGeneration = 0;

  void invalidate() { dirty = true; window.requestUpdate(); }
  void refreshAppColours() {
    if(!appColours.refresh(appearance.colourSource))return;
    ink=rgbHex(appColours.palette.onSurface);muted=rgbHex(appColours.palette.muted);accent=rgbHex(appColours.palette.primary);
    invalidate();
  }
  void connectNoctalia() {
    if(connectingNoctalia)return;
    connectingNoctalia=true;noctaliaConnectionStatus="Connecting to Noctalia…";invalidate();
    launch([this]{
      std::string result="Connected. Save to keep Noctalia as the app's colour source.";
      try{connectNoctaliaAppPalette(&alive);}catch(const std::exception& e){result=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,result]{if(!alive)return;connectingNoctalia=false;noctaliaConnectionStatus=result;refreshAppColours();invalidate();});
    });
  }
  void chooseColourSource(const std::string& source) {
    appearance.colourSource=source;refreshAppColours();previewAppearance();
    if(source=="noctalia")connectNoctalia();
  }
  std::string backdropDisplay() const {
    const auto* info=runtime.connection.findOutputByWl(runtime.connection.outputForSurface(window.wlSurface()));
    return info?info->connectorName:std::string{};
  }
  void updateAppBackdrop() {
    const auto path=appearance.backdrop=="desktop"?desktopBackdrop:appearance.backdrop=="custom"?appearance.backdropPath:std::string{};
    if(path==loadedBackdrop)return;
    loadedBackdrop=path;backdropError.clear();appBackdrop.clear();hasBackdropImage=false;
    if(!path.empty()) {
      TransitionConfig instant;instant.effect="instant";
      appBackdrop.load(path,"cover",instant,1920,[this](bool ok){
        if(!ok)backdropError="Backdrop image unavailable. Choose another image.";
        invalidate();
      });
    }
    invalidate();
  }
  void refreshDesktopBackdrop() {
    if(appearance.backdrop!="desktop" || refreshingBackdrop)return;
    refreshingBackdrop=true;const auto display=backdropDisplay();
    launch([this,display]{
      std::string path;
      try {
        const auto result=request({{"command","status"}});
        path=desktopBackdropPath(result.at("outputs"),display);
        if(!path.empty() && isVideo(path))path=mediaPoster(path,&alive).string();
      }catch(const std::exception&){}
      if(!alive)return;
      DeferredCall::callLater([this,display,path]{
        if(!alive)return;
        refreshingBackdrop=false;
        if(appearance.backdrop!="desktop" || display!=backdropDisplay())return;
        desktopBackdrop=path;updateAppBackdrop();
      });
    });
  }
  void chooseBackdrop(const std::string& source) {
    if(source=="desktop" && appearance.backdrop!="desktop")desktopBackdrop.clear();
    editingBackdrop=false;appearance.backdrop=source;previewAppearance();
  }
  void beginBackdropPath() {
    backdropDraft=appearance.backdropPath;editingBackdrop=true;replaceInput=true;
    pageScroll=std::max(pageScroll,762.F-window.height());
    appearanceStatus="Enter an image path, then Use image. Save keeps it for next time.";invalidate();
  }
  void useBackdropPath() {
    if(checkingBackdrop)return;
    auto path=backdropDraft;
    if(path=="~" || path.starts_with("~/"))if(const auto* home=std::getenv("HOME"))path.replace(0,1,home);
    const auto draft=backdropDraft;checkingBackdrop=true;
    launch([this,path,draft]{
      std::string error,resolved;
      try {
        if(path.empty() || !fs::is_regular_file(path) || isVideo(path))throw std::runtime_error("Not a readable still image: "+path);
        resolved=fs::absolute(path).lexically_normal().string();
        RasterDecoder decoder;
        if(!decoder.loadFile(resolved,128,false))throw std::runtime_error("Could not decode this image.");
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,draft,resolved,error]{
        if(!alive)return;
        checkingBackdrop=false;
        if(!editingBackdrop || backdropDraft!=draft)return;
        if(!error.empty()){appearanceStatus=error;invalidate();return;}
        appearance.backdrop="custom";appearance.backdropPath=resolved;editingBackdrop=false;previewAppearance();
      });
    });
  }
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
        palette = std::move(result); generated = palette; paletteDraft = draft; pageScroll = 0; editingRole.clear();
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
  void beginPath() { colors = about = layerSettings = editingBorder = importingEffect = editingEffectSearch = false; editingRole.clear(); editingPath = true; editingSearch = false; replaceInput = true; pathDraft = directory.string(); invalidate(); }
  void openFolder() {
    std::error_code error;
    auto expanded = pathDraft;
    if (expanded == "~" || expanded.starts_with("~/")) {
      if (const auto* home = std::getenv("HOME")) expanded.replace(0, 1, home);
    }
    const auto path = fs::absolute(expanded, error).lexically_normal();
    if (pathDraft.empty() || error || !fs::is_directory(path, error)) {
      status = "Choose an existing, readable folder."; invalidate(); return;
    }
    try {
      // Save only the library, without committing unsaved layout edits.
      auto saved = loadLayerConfig();
      saved.directory = path.string();
      saveLayerConfig(saved);
      layerConfig.directory = saved.directory;
    } catch (const std::exception& e) {
      status = "Could not save default folder: " + std::string(e.what()); invalidate(); return;
    }
    directory = path; editingPath = false; remote = false; query.clear(); rescan();
  }
  void paste() {
    const auto field = editingBackdrop ? "backdrop" : importingEffect ? "effect-import" : editingEffectSearch ? "effect-search" : editingBorder ? "border" : !editingRole.empty() ? "role" : editingPath ? "path" : "search";
    const auto role = editingRole;
    work([this, field = std::string(field), role] {
      const auto result = runTool({"wl-paste", "--no-newline", "--type", "text"}, std::chrono::seconds(3), &alive);
      if (result.code) throw std::runtime_error("No text is available on the clipboard");
      auto value = result.output.substr(0, 4096);
      std::erase(value, '\n'); std::erase(value, '\r');
      DeferredCall::callLater([this, value, field, role] {
        if (!alive) return;
        if(field=="backdrop" && editingBackdrop){backdropDraft=value;replaceInput=false;}
        else if(field=="effect-search" && editingEffectSearch){effectQuery=value;pageScroll=0;replaceInput=false;}
        else if(field=="effect-import" && importingEffect){importDraft=value;replaceInput=false;}
        else if (field == "border" && editingBorder) { hexDraft = value; borderRoleDraft.clear();if(validHex(hexDraft))borderHsv=hsvFromHex(hexDraft);replaceHex = false; }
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
    if (event.type == PointerEvent::Type::Leave) { draggingColour=0;gallery.setHover({});if(galleryNode)galleryNode->markPaintDirty();window.requestRedraw(); pointerInside = pointerDown = draggingOpacity = draggingFrosting = draggingScroll = draggingPlacement = false; hoveredEffect.clear(); updateControls(); invalidate(); }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) pointerInside = true;
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT) {
      pointerDown = event.pressed;
      if (!event.pressed) {draggingColour=0;draggingOpacity = draggingFrosting = draggingScroll = draggingPlacement = false;}
      updateControls();
    }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      const bool wasInSidebar = px < 188;
      px = event.sx; py = event.sy; updateControls();
      if (px < 188 || wasInSidebar) invalidate();
      if(galleryActive() && !viewMenu && !libraryEffects && !libraryReveal) {
        auto hit=gallery.hit(px-216,py-224);
        if(gallery.view==GalleryView::Fan && event.type==PointerEvent::Type::Enter)hit.reset();
        gallery.setHover(hit);
        if(galleryNode)galleryNode->markPaintDirty();
        window.requestRedraw();
        if(hit && *hit!=selected && !editingPath && !editingSearch &&
            (gallery.view==GalleryView::Fan || (!gallery.moving() && std::hypot(px-hoverAnchorX,py-hoverAnchorY)>8))) {
          hoverAnchorX=px;hoverAnchorY=py;selectFromPointer(*hit);
        }
      }
      if (draggingScroll && scrollLimit > 0) {
        const float track = scrollBottom - scrollTop;
        const float thumb = std::max(28.0F, track * track / (track + scrollLimit));
        pageScroll = std::clamp((py - scrollTop - scrollGrab) / (track - thumb) * scrollLimit, 0.0F, scrollLimit);
        invalidate();
      }
      if (draggingPlacement) updatePlacement();
      if(draggingColour)updateBorderColour();
      std::string hovered;
      for(const auto& card:effectCards)if(inside(card.bounds,px,py)){hovered=card.id;break;}
      if(hovered!=hoveredEffect){hoveredEffect=hovered;effectPhase=0; if(!hovered.empty())window.requestFrameTick();}
      if (draggingOpacity) setOpacityFromPointer();
      if (draggingFrosting) setFrostingFromPointer();
      if (event.type == PointerEvent::Type::Enter) runtime.connection.setCursorShape(event.serial, 1);
    }
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT && event.pressed) {
      if(editingBorder && borderRoleDraft.empty() && py>=scrollTop && py<scrollBottom){
        const float cy=py+pageScroll;
        if(inside(colourPlane,px,cy))draggingColour=1;
        else if(inside(hueStrip,px,cy))draggingColour=2;
        if(draggingColour){updateBorderColour();return;}
      }
      if (scrollLimit > 0 && px >= window.width() - 22 && py >= scrollTop && py < scrollBottom) {
        const float track = scrollBottom - scrollTop;
        const float thumb = std::max(28.0F, track * track / (track + scrollLimit));
        const float start = scrollTop + (track - thumb) * pageScroll / scrollLimit;
        if (py >= start && py < start + thumb) { draggingScroll = true; scrollGrab = py - start; }
        else scrollBy(py < start ? -track * .8F : track * .8F);
        return;
      }
      if(placementBounds.h>0 && inside(placementBounds,px,py)){
        draggingPlacement=true;updatePlacement();return;
      }
      const float contentY = py + pageScroll;
      if (layerSettings && appearanceTab && py >= scrollTop && py < scrollBottom && px >= 216 && px <= window.width() - 30) {
        if (contentY >= 194 && contentY <= 226) { draggingOpacity = true; setOpacityFromPointer(); return; }
        if (contentY >= 356 && contentY <= 388) { draggingFrosting = true; setFrostingFromPointer(); return; }
      }
      if (py < 58 && px > 188 && px < window.width() - 130) { window.beginMove(event.serial); return; }
      for (const auto& hit : hits) if (px >= hit.x && px < hit.x + hit.w && py >= hit.y && py < hit.y + hit.h) {
        auto action = hit.action; action(); return;
      }
      if (viewMenu || libraryEffects || libraryReveal) { viewMenu = libraryEffects = libraryReveal = false; invalidate(); return; }
      if(galleryActive()) {
        auto hit=gallery.hit(px-216,py-224);
        if(hit){editingPath=editingSearch=false;selectFromPointer(*hit);apply();return;}
      }
      editingPath = editingSearch = false;
    }
    if (event.type == PointerEvent::Type::Axis && event.axis == 0 && event.axisValue != 0
        && (!galleryActive() || libraryEffects || libraryReveal) && !draggingPlacement && px >= 188 && py >= scrollTop && py < scrollBottom) {
      const bool smooth = event.axisSource == WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource == WL_POINTER_AXIS_SOURCE_CONTINUOUS;
      scrollBy(smooth ? event.axisValue : (event.axisLines ? event.axisLines * 42 : event.axisValue * 2.8F));
      return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && galleryActive() && !viewMenu && !libraryEffects && !libraryReveal && !filtered.empty() && px >= 216 && py >= 224 && py < window.height() - 152) {
      if(gallery.grid()) {
        if(event.axis!=0)return;
        hoverAnchorX=px;hoverAnchorY=py;
        const double lines=event.axisLines?event.axisLines:event.axisValue/((event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS)?40.0:15.0);
        const int rows=gridWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(rows){selected=gallery.scroll(rows);invalidate();window.requestFrameTick();}
      } else if(event.axis==0) {
        const bool smooth=event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS;
        const double lines=event.axisLines?event.axisLines:event.axisValue/(smooth?40.0:15.0);
        const int steps=browseWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(steps){selected=gallery.browseWheel(steps);invalidate();window.requestFrameTick();}
      }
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
    if(editingBackdrop) {
      if(event.sym==XKB_KEY_Escape){editingBackdrop=false;invalidate();return;}
      if(event.modifiers & KeyMod::Ctrl) {
        if(event.sym==XKB_KEY_a || event.sym==XKB_KEY_A)replaceInput=true;
        if(event.sym==XKB_KEY_v || event.sym==XKB_KEY_V)paste();
      } else if(event.sym==XKB_KEY_Return)useBackdropPath();
      else if(event.sym==XKB_KEY_BackSpace) {
        if(replaceInput)backdropDraft.clear();
        else if(!backdropDraft.empty()){auto n=backdropDraft.size()-1;while(n && (static_cast<unsigned char>(backdropDraft[n])&0xc0)==0x80)--n;backdropDraft.erase(n);}
        replaceInput=false;
      } else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Alt|KeyMod::Super))) {
        if(replaceInput){backdropDraft.clear();replaceInput=false;}
        char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));
        if(n>1 && backdropDraft.size()<4096)backdropDraft.append(encoded,n-1);
      }
      invalidate();return;
    }
    if(event.sym==XKB_KEY_F11){window.toggleFullscreen();return;}
    if (event.sym == XKB_KEY_F2) { openLayerSettings(); return; }
    if (event.sym == XKB_KEY_F3) { openLayerSettings(); appearanceTab = true; invalidate(); return; }
    if (event.sym == XKB_KEY_F4) { openEffects(); return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_l || event.sym == XKB_KEY_L)) { beginPath(); return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_f || event.sym == XKB_KEY_F)) {
      if(layerSettings && effectsTab && effectMenu){importingEffect=false;editingEffectSearch=true;replaceInput=true;invalidate();return;}
      colors = about = layerSettings = editingBorder = importingEffect = editingEffectSearch = false; editingRole.clear();
      editingSearch = true; editingPath = false; replaceInput = true; invalidate(); return;
    }
    if ((importingEffect || editingEffectSearch || editingPath || editingSearch || !editingRole.empty() || editingBorder) && (event.modifiers & KeyMod::Ctrl)) {
      if (event.sym == XKB_KEY_a || event.sym == XKB_KEY_A) { replaceInput = replaceHex = true; invalidate(); return; }
      if (event.sym == XKB_KEY_v || event.sym == XKB_KEY_V) { paste(); return; }
    }
    if (event.sym == XKB_KEY_Escape) {
      if(editingEffectSearch)editingEffectSearch=false;
      else if (viewMenu) viewMenu = false;
      else if (libraryEffects || libraryReveal) libraryEffects = libraryReveal = false;
      else if (galleryActive() && gallery.preview) gallery.preview=false;
      else if (importingEffect) {importingEffect=false;effectMenu=true;}
      else if (layerSettings && effectsTab && !effectMenu) effectMenu=true;
      else if (layerSettings && effectMenu) {effectMenu=false;layerSettings=false;}
      else if (editingBorder) closeBorderPicker();
      else if (layerSettings && !appearanceTab && !effectsTab && !selectorLibrary) selectorLibrary=true;
      else if (layerSettings) layerSettings = false;
      else if (!editingRole.empty()) editingRole.clear();
      else if (colors && themeTargetsPage) themeTargetsPage = false;
      else if (colors) colors = false;
      else if (about) about = false;
      else if (editingPath || editingSearch) { editingPath = editingSearch = false; }
      else running = false;
      invalidate(); return;
    }
    if(importingEffect || editingEffectSearch){
      auto& input=importingEffect?importDraft:effectQuery;
      if(event.sym==XKB_KEY_Return){if(importingEffect)importEffect();else editingEffectSearch=false;}
      else if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Page_Up)scrollBy(event.sym==XKB_KEY_Page_Down?200:-200);
      else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)input.clear();else if(!input.empty()){auto n=input.size()-1;while(n && (static_cast<unsigned char>(input[n])&0xc0)==0x80)--n;input.erase(n);}replaceInput=false;}
      else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Ctrl|KeyMod::Alt|KeyMod::Super))){
        if(replaceInput){input.clear();replaceInput=false;}char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && input.size()<4096)input.append(encoded,n-1);
      }
      if(editingEffectSearch)pageScroll=0;
      invalidate();return;
    }
    if (!galleryActive() && editingRole.empty()
        && (event.sym == XKB_KEY_Page_Down || event.sym == XKB_KEY_Page_Up)) {
      scrollBy((event.sym == XKB_KEY_Page_Down ? 1 : -1) * (scrollBottom - scrollTop) * .8F);
      return;
    }
    if (layerSettings) {
      if (effectsTab) {
        if(effectMenu){if(event.sym==XKB_KEY_Return){effectMenu=false;closeEffectMenu();}return;}
        if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveEffects();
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
        else if (event.sym == XKB_KEY_b) { chooseBackdrop(appearance.backdrop=="none"?"desktop":appearance.backdrop=="desktop"?"custom":"none"); }
        else if (event.sym == XKB_KEY_i && appearance.backdrop=="custom")beginBackdropPath();
        else if (event.sym == XKB_KEY_c)chooseColourSource(appearance.colourSource=="builtin"?"noctalia":"builtin");
        else if (event.sym == XKB_KEY_Home) { appearance.opacity = 0; previewAppearance(); }
        else if (event.sym == XKB_KEY_End) { appearance.opacity = 100; previewAppearance(); }
        else if (event.sym == XKB_KEY_g) { appearance.glassButtons = !appearance.glassButtons; previewAppearance(); }
        invalidate(); return;
      }
      if(selectorLibrary){
        if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8)chooseSelectorLayout(event.sym-XKB_KEY_1);
        else if(event.sym==XKB_KEY_Return)chooseSelectorLayout(selectorIndex());
        return;
      }
      if (editingBorder) {
        if (event.sym == XKB_KEY_Return) {
          commitBorderColour();
        } else if((event.modifiers & KeyMod::Ctrl) && (event.sym==XKB_KEY_s || event.sym==XKB_KEY_S)) {
          if(commitBorderColour())saveLayerSettings(false);
        } else if (event.sym == XKB_KEY_BackSpace) {
          borderRoleDraft.clear();
          if (replaceHex) hexDraft.clear(); else if (!hexDraft.empty()) hexDraft.pop_back();
          replaceHex = false;
        } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
          borderRoleDraft.clear();
          if (replaceHex) { hexDraft.clear(); replaceHex = false; }
          if (hexDraft.size() < 7) hexDraft += static_cast<char>(event.utf32);
        }
        if(validHex(hexDraft))borderHsv=hsvFromHex(hexDraft);
      } else if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveLayerSettings(false);
      else if (event.sym == XKB_KEY_Return) saveLayerSettings(true);
      else if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8) chooseSelectorLayout(event.sym-XKB_KEY_1);
      else if(event.sym==XKB_KEY_g) cycleSelectorLayout(1);
      else if (event.sym == XKB_KEY_Up) settingsRow = (settingsRow + selectorRows().size()-1) % selectorRows().size();
      else if (event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab) settingsRow = (settingsRow + 1) % selectorRows().size();
      else if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Right) adjustLayerSetting(settingsRow, event.sym == XKB_KEY_Right ? 1 : -1);
      if (!editingBorder && (event.sym == XKB_KEY_Up || event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab)) {
        if(!selectorAdvanced){selectorAdvanced=true;scrollPage="selector-fine";}
        const float y = selectorRowY(settingsRow);
        if (y < scrollTop + pageScroll) pageScroll = y - scrollTop;
        else if (y + 38 > scrollBottom + pageScroll) pageScroll = y + 38 - scrollBottom;
      }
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
        if (event.sym == XKB_KEY_Return) {
          const auto roles = colorRoles();
          const auto first = static_cast<std::size_t>(std::max(0.0F, std::ceil((scrollTop + pageScroll - 210) / 52))) * 2;
          editingRole = roles[std::min(first, roles.size() - 1)]; pageScroll = scrollLimit;
          hexDraft = palette["colors"][editingRole][colorMode]["color"].get<std::string>(); replaceHex = true;
        }
      }
      invalidate(); return;
    }
    if (about) return;
    if (libraryEffects || libraryReveal) {
      if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down)scrollBy(140);
      else if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up)scrollBy(-140);
      return;
    }
    if (event.sym == XKB_KEY_Return) {
      if (editingPath) openFolder();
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
    if(event.sym==XKB_KEY_Left || event.sym==XKB_KEY_z || event.sym==XKB_KEY_Z)step=-1;
    if(event.sym==XKB_KEY_Right || event.sym==XKB_KEY_x || event.sym==XKB_KEY_X)step=1;
    if(event.sym==XKB_KEY_Up)step=(gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex)?-columns:-1;
    if(event.sym==XKB_KEY_Down)step=(gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex)?columns:1;
    if(event.sym==XKB_KEY_Page_Up)step=-gallery.capacity();
    if(event.sym==XKB_KEY_Page_Down)step=gallery.capacity();
    if(step){galleryHeldKey=event.key;galleryRepeating=event.repeat;navigateGallery(step,event.repeat);}
  }

  std::string pageId() const {
    if(layerSettings && editingBorder)return "border-colour";
    if (layerSettings) return appearanceTab ? "appearance" : effectsTab ? (importingEffect ? "import" : effectMenu ? (addingEffects?"add-effects":"effect-list") : "effects") : selectorLibrary?"picker-library":selectorAdvanced?"selector-fine":"selector";
    if (galleryActive() && (libraryEffects || libraryReveal)) return libraryEffects ? "library-effects" : "library-reveal";
    if (colors) return themeTargetsPage ? "theme-targets" : "palette";
    return about ? "about" : remote ? "wallhaven" : "library";
  }
  void scrollBy(float delta) {
    pageScroll = std::clamp(pageScroll + delta, 0.0F, scrollLimit);
    invalidate();
  }
  // Page renderers use window coordinates; the clipped subtree translates them
  // together. Hit and blur bounds use the same scroll offset in surface space.
  void beginScroll(float top, float bottom, float contentBottom) {
    scrollTop = top; scrollBottom = bottom;
    scrollLimit = std::max(0.0F, contentBottom - bottom);
    pageScroll = std::clamp(pageScroll, 0.0F, scrollLimit);
    auto viewport = std::make_unique<RectNode>();
    viewport->setPosition(188, top); viewport->setSize(window.width() - 188, bottom - top);
    viewport->setStyle({.fillMode = FillMode::None}); viewport->setClipChildren(true);
    auto content = std::make_unique<Node>();
    content->setPosition(-188, -top - pageScroll); content->setSize(window.width(), contentBottom);
    scrollContent = content.get(); viewport->addChild(std::move(content)); root->addChild(std::move(viewport));
  }
  void endScroll() {
    scrollContent = nullptr;
    if (scrollLimit <= 0) return;
    const float track = scrollBottom - scrollTop;
    const float thumb = std::max(28.0F, track * track / (track + scrollLimit));
    rect(*root, window.width() - 15, scrollTop, 5, track, rgbHex(appColours.palette.outline), 2);
    rect(*root, window.width() - 15, scrollTop + (track - thumb) * pageScroll / scrollLimit, 5, thumb, accent, 2);
  }
  Hit visibleBounds(float x, float y, float w, float h) const {
    if (!scrollContent) return {x, y, w, h, {}};
    const float top = std::max(scrollTop, y - pageScroll);
    return {x, top, w, std::max(0.0F, std::min(scrollBottom, y - pageScroll + h) - top), {}};
  }
  void hit(float x, float y, float w, float h, std::function<void()> action) {
    auto bounds = visibleBounds(x, y, w, h);
    if (bounds.h <= 0) return;
    bounds.action = std::move(action); hits.push_back(std::move(bounds));
  }
  Node& contentParent() { return scrollContent ? *scrollContent : *root; }
  RectNode* rect(Node& parent, float x, float y, float w, float h, Color fill, float radius = 0) {
    auto node = std::make_unique<RectNode>(); auto* ptr = node.get();
    node->setPosition(x, y); node->setSize(w, h); node->setStyle({.fill = fill, .radius = radius});
    (scrollContent && &parent == root.get() ? *scrollContent : parent).addChild(std::move(node)); return ptr;
  }
  void text(Node& parent, float x, float y, const std::string& value, float size, Color color, float width = 0, TextEllipsize ellipsize = TextEllipsize::End) {
    auto node = std::make_unique<TextNode>();
    node->setPosition(x, y + size); node->setSize(width ? width : 600, size + 8);
    node->setText(value); node->setFontSize(size); node->setColor(color);
    node->setMaxWidth(width); node->setMaxLines(1); node->setEllipsize(ellipsize);
    (scrollContent && &parent == root.get() ? *scrollContent : parent).addChild(std::move(node));
  }
  void button(float x, float y, float w, const std::string& label, std::function<void()> action, bool strong = false, float height = 38) {
    auto node = std::make_unique<GlassNode>();
    if(appearance.colourSource=="noctalia") {
      node->base=rgbHex(appColours.palette.container);node->sheen=rgbHex(appColours.palette.onSurface);
      node->accent=accent;node->error=rgbHex(appColours.palette.error);
    }
    node->setPosition(x, y); node->setSize(w, height);
    auto* body = node.get(); contentParent().addChild(std::move(node));
    const auto bounds = visibleBounds(x, y, w, height);
    controlBounds.push_back(bounds);
    const bool hovered = pointerInside && px >= bounds.x && px < bounds.x + bounds.w && py >= bounds.y && py < bounds.y + bounds.h;
    controls.push_back({body, strong, hovered, hovered && pointerDown, label == "×"});
    styleGlass(controls.back(), appearance.glassButtons, appearance.frosting, tintGlassFallback);
    const float padding = std::min(14.0F, w * 0.1F);
    const float labelWidth = w - padding * 2;
    const auto metrics = window.renderTarget().renderer().measureText(label, 13, {}, labelWidth, 1);
    auto caption = std::make_unique<TextNode>();
    // TextNode's position is a baseline, not the top-left of its visible glyphs.
    caption->setPosition(x + (w - metrics.inkRight - metrics.inkLeft) / 2,
                         y + (height - metrics.inkTop - metrics.inkBottom) / 2);
    caption->setSize(labelWidth, 21); caption->setText(label); caption->setFontSize(13);
    caption->setMaxWidth(labelWidth); caption->setMaxLines(1);
    caption->setColor(strong && !appearance.glassButtons ? rgbHex(appColours.palette.onPrimary) : ink);
    contentParent().addChild(std::move(caption));
    hit(x, y, w, height, std::move(action));
  }
  void updateCompositorBlur() {
    std::vector<BlurBox> boxes;
    if (appearance.glassButtons && !hasBackdropImage && appearance.frosting > 0) {
      for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto* n = controls[i].body;
        const auto& bounds = controlBounds[i];
        const float screenY = n->y() - (n->parent() == root.get() ? 0 : pageScroll);
        // Surface-local integer scanlines follow the same 10px corners as GlassNode.
        const int height = static_cast<int>(n->height()), width = static_cast<int>(n->width());
        const float radius = std::min({10.0F, width / 2.0F, height / 2.0F});
        for (int row = 0; row < height; ++row) {
          const float edge = std::max(radius - (row + .5F), row + .5F - (height - radius));
          const int inset = edge > 0 ? static_cast<int>(std::ceil(radius - std::sqrt(std::max(0.0F, radius * radius - edge * edge)))) : 0;
          if (width > inset * 2 && screenY + row >= bounds.y && screenY + row < bounds.y + bounds.h)
            boxes.push_back({static_cast<int>(n->x()) + inset, static_cast<int>(screenY) + row, width - inset * 2, 1});
        }
      }
    }
    runtime.connection.extension<CompositorBlur>().apply(window.wlSurface(), boxes);
  }
  void updateControls() {
    bool changed = false;
    for (std::size_t i = 0; i < controls.size(); ++i) {
      auto& control = controls[i];
      const auto& bounds = controlBounds[i];
      const bool hovered = pointerInside && px >= bounds.x && px < bounds.x + bounds.w
        && py >= bounds.y && py < bounds.y + bounds.h;
      const bool pressed = hovered && pointerDown;
      if (hovered == control.hovered && pressed == control.pressed) continue;
      control.hovered = hovered; control.pressed = pressed; styleGlass(control, appearance.glassButtons, appearance.frosting, tintGlassFallback); changed = true;
    }
    if (changed) window.requestRedraw();
  }
  void previewAppearance() {
    refreshAppColours();updateAppBackdrop();refreshDesktopBackdrop();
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
    if(editingBackdrop || checkingBackdrop){appearanceStatus="Use or cancel the image path before saving.";invalidate();return;}
    try { saveAppearance(appearance); savedAppearance = appearance; appearanceStatus = "Appearance saved."; }
    catch (const std::exception& e) { appearanceStatus = e.what(); }
    invalidate();
  }
  bool effectsActive() const { return layerSettings && effectsTab && !effectMenu && !importingEffect; }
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
    if(previewItems.empty()){
      for(const auto* name:{"warm.png","cool.png"}){const auto path=previewAsset(name);if(fs::exists(path)){Item item;item.path=path.string();item.name="Example wallpaper";previewItems.push_back(item);}}
    }
    loadPreview();
  }
  void openEffects() {
    openLayerSettings(); effectsTab = true; effectMenu=true; addingEffects=false; importingEffect=false; prepareEffectSamples();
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
  void chooseEffectId(const std::string& id) {
    const auto* effect=effectLibrary.find(id);if(!effect)return;
    if(transition.effect!=id){transition.duration=effect->duration;transition.direction=std::string(defaultTransitionDirection(id));}
    transition.effect=id;transition.shader=effect->shader;effectMenu=importingEffect=editingEffectSearch=false;
    changeEffectSettings(true);
    if(!preview.ready())resetPreview();
  }
  void cycleEffect(int direction=1) {
    std::vector<std::string> ids;for(const auto& e:effectLibrary.effects)if(e.enabled)ids.push_back(e.id);
    if(ids.empty())return;
    const auto found=std::ranges::find(ids,transition.effect);
    int index=found==ids.end()?0:found-ids.begin();
    chooseEffectId(ids[(index+direction+ids.size())%ids.size()]);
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
  void closeEffectMenu() {
    effectMenu = false; schedulePreview();
    if (preview.animating() && (previewPlaying || previewStepping)) window.requestFrameTick();
    invalidate();
  }
  void saveEffects() {
    transition.direction = effectiveTransitionDirection(transition.effect, transition.direction);
    try { saveTransitionConfig(transition); savedTransition = transition; effectsStatus = "Saved · Shared by Library, Wallhaven and command-line wallpaper changes."; }
    catch (const std::exception& e) { effectsStatus = e.what(); }
    invalidate();
  }
  static bool inside(const Hit& b,float x,float y){return x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h;}
  void paragraph(float x,float y,const std::string& value,float width,float size=12,int lines=3){
    auto node=std::make_unique<TextNode>();node->setPosition(x,y+size);node->setSize(width,(size+6)*lines);
    node->setText(value);node->setFontSize(size);node->setColor(muted);node->setMaxWidth(width);node->setMaxLines(lines);
    contentParent().addChild(std::move(node));
  }
  std::pair<float,float> editorDisplay() const {
    for(const auto& display:runtime.connection.outputs())if(output=="*" || output==display.connectorName){
      const auto w=display.logicalWidth>0?display.logicalWidth:display.width;
      const auto h=display.logicalHeight>0?display.logicalHeight:display.height;
      if(w>0 && h>0)return {static_cast<float>(w),static_cast<float>(h)};
    }
    return {1920,1080};
  }
  void diagram(float x,float y,float width,float height,int index,bool guides=false){
    auto box=std::make_unique<RectNode>();box->setPosition(x,y);box->setSize(width,height);
    box->setStyle({.fill=rgbHex(appColours.palette.sidebar),.radius=6});box->setClipChildren(true);
    auto node=std::make_unique<LayoutDiagramNode>();node->setSize(width,height);node->config=layerConfig;node->index=index;
    const auto [dw,dh]=editorDisplay();node->displayWidth=dw;node->displayHeight=dh;node->guides=guides;node->tool=placementTool;
    box->addChild(std::move(node));contentParent().addChild(std::move(box));
  }
  void renderPickerLibrary(float left,float area,float /*w*/,float h){
    const int columns=area>=760?3:2;const float cell=(area-(columns-1)*16)/columns;
    beginScroll(126,h-88,126+((8+columns-1)/columns)*210);
    for(int i=0;i<8;++i){
      const float x=left+(i%columns)*(cell+16),y=126+(i/columns)*210;
      rect(*root,x,y,cell,194,rgbHex(appColours.palette.elevated),10);
      diagram(x+10,y+10,cell-20,108,i);
      text(*root,x+12,y+128,std::string(galleryNames[i]),16,ink,cell-24);
      paragraph(x+12,y+153,std::string(layoutDescription(i)),cell-24,11,2);
      if(savedLayerView==galleryIds[i])text(*root,x+cell-100,y+12,"Saved picker",10,accent,90);
      hit(x,y,cell,194,[this,i]{chooseSelectorLayout(i);});
    }
    endScroll();text(*root,left,h-61,"Choose a card to edit · 1–8 opens a layout · Changes apply when saved",11,muted,area);
  }
  float placementHeight(float area) const {
    const auto [dw,dh]=editorDisplay();return std::min(std::clamp(window.height()-390.F,130.F,260.F),area*dh/dw);
  }
  void renderPlacement(float left,float area){
    const int index=selectorIndex();
    std::vector<std::pair<PlacementTool,std::string>> modes{{PlacementTool::Move,index==7?"Place focus":"Position"},{PlacementTool::Height,"Band height"}};
    if(index==7)modes.insert(modes.begin()+1,{PlacementTool::Aim,"Aim fan"});
    if(index==1 || index==4 || index==5 || index==6)modes.push_back({PlacementTool::Cards,"Card size"});
    if(index!=2 && index!=3)modes.push_back({PlacementTool::Angle,index==7?"Fan opening":"Angle"});
    if(index==4)modes.push_back({PlacementTool::Ring,"Ring size"});
    const float cell=(area-(modes.size()-1)*6)/modes.size();
    for(std::size_t i=0;i<modes.size();++i){const auto [tool,label]=modes[i];
      button(left+i*(cell+6),182,cell,label,[this,tool]{placementTool=tool;invalidate();},placementTool==tool,34);
    }
    paragraph(left,232,std::string(placementHelp(index,placementTool)),area,12,2);
    const auto [dw,dh]=editorDisplay();const float height=placementHeight(area),width=height*dw/dh;
    const float x=left+(area-width)/2,y=278;
    diagram(x,y,width,height,index,true);
    placementBounds=visibleBounds(x,y,width,height);
    // Keep the original canvas dimensions for pointer mapping even when partly clipped.
    placementCanvas={x,y,width,height,{}};
    if(placementTool==PlacementTool::Angle || placementTool==PlacementTool::Aim){
      const auto style=editorStyle(layerConfig,index);const float degrees=placementTool==PlacementTool::Aim?fanDirectionDegrees(style):index==7?style.fanSpread:style.angle;
      text(*root,left,y+height+10,std::to_string(static_cast<int>(std::round(degrees)))+(placementTool==PlacementTool::Aim?"° · 0° up · 90° right · 180° down · 270° left":"° · drag left / right to adjust"),12,accent,area);
    }else text(*root,left,y+height+10,"Screen preview · "+std::to_string(static_cast<int>(dw))+" × "+std::to_string(static_cast<int>(dh)),11,muted,area);
  }
  void updatePlacement(){
    if(placementCanvas.w<=0 || placementCanvas.h<=0)return;
    const float x=(px-placementCanvas.x)/placementCanvas.w,y=(py+pageScroll-placementCanvas.y)/placementCanvas.h;
    const auto [dw,dh]=editorDisplay();placeLayout(layerConfig,selectorIndex(),placementTool,x,y,dw,dh);
    settingsStatus="Placement updated. Save to use it with your hotkey.";invalidate();
  }
  fs::path previewAsset(const char* name) const {
    auto local=fs::read_symlink("/proc/self/exe").parent_path().parent_path()/"data/previews"/name;
    if(fs::exists(local))return local;
    return fs::path(BALLPAPER_INSTALL_ASSETS).parent_path()/"previews"/name;
  }
  void prepareEffectSamples(){
    if(sampleA.ready() && sampleB.ready())return;
    const auto a=previewAsset("warm.png"),b=previewAsset("cool.png");
    if(fs::exists(a) && !sampleA.loading())sampleA.load(a.string(),"cover",{},320,[](bool){});
    if(fs::exists(b) && !sampleB.loading())sampleB.load(b.string(),"cover",{},320,[](bool){});
  }
  void changeEffectMembership(const std::string& id,bool enabled){
    try{
      auto next=effectLibrary;auto* e=next.find(id);if(!e)return;e->enabled=enabled;
      saveEffectLibrary(next);effectLibrary=std::move(next);
      effectsStatus=enabled?"Added to My effects.":"Removed from My effects. Restore it under Add effects; saved settings are unchanged.";
      hoveredEffect.clear();invalidate();
    }catch(const std::exception& e){effectsStatus=e.what();invalidate();}
  }
  void renderEffectLibrary(float left,float area,float w,float h){
    button(left,126,140,addingEffects?"← My effects":"Add effects",[this]{addingEffects=!addingEffects;effectQuery.clear();editingEffectSearch=false;invalidate();});
    button(w-192,126,162,"Import effect…",[this]{importingEffect=true;editingEffectSearch=false;importError.clear();replaceInput=true;invalidate();},true);
    rect(*root,left,174,area,28,rgbHex(appColours.palette.elevated),6);
    text(*root,left+10,182,effectQuery.empty()&&!editingEffectSearch?"Find effects…  ·  Ctrl+F":effectQuery+(editingEffectSearch?"│":""),12,muted,area-20);
    hit(left,174,area,28,[this]{editingEffectSearch=true;replaceInput=true;invalidate();});
    std::vector<const EffectDefinition*> entries;for(const auto& e:effectLibrary.effects)if(e.enabled!=addingEffects && (effectQuery.empty() || lower(e.name+" "+e.description).find(lower(effectQuery))!=std::string::npos))entries.push_back(&e);
    const int columns=area>=760?3:2;const float cell=(area-(columns-1)*14)/columns;
    beginScroll(208,h-112,208+((entries.size()+columns-1)/columns)*206);
    TransitionNode from,to;sampleA.paint(from);sampleB.paint(to);
    for(std::size_t i=0;i<entries.size();++i){
      const auto& e=*entries[i];const float x=left+(i%columns)*(cell+14),y=208+(i/columns)*206;
      if(y+194-pageScroll<scrollTop || y-pageScroll>scrollBottom)continue;
      rect(*root,x,y,cell,194,rgbHex(appColours.palette.elevated),10);
      auto node=std::make_unique<TransitionNode>();node->setPosition(x+8,y+8);node->setSize(cell-16,88);
      node->current=to.current;node->previous=from.current;node->config.effect=e.id;node->config.shader=e.shader;
      node->config.direction=std::string(defaultTransitionDirection(e.id));node->config.duration=e.duration;
      node->progress=hoveredEffect==e.id?std::min(effectPhase,1.F):.42F;
      effectTileNodes.push_back({e.id,node.get()});contentParent().addChild(std::move(node));
      text(*root,x+10,y+105,e.name,14,ink,cell-20);
      paragraph(x+10,y+129,e.description,cell-20,11,2);
      text(*root,x+10,y+171,e.id==savedTransition.effect?"Desktop default":e.custom()?"Imported":"Built-in",10,accent,cell-94);
      button(x+cell-82,y+162,72,addingEffects?"Add":"Remove",[this,id=e.id]{changeEffectMembership(id,addingEffects);},false,26);
      effectCards.push_back({visibleBounds(x,y,cell,158),e.id});
      hit(x,y,cell,158,[this,id=e.id]{chooseEffectId(id);});
    }
    if(entries.empty())paragraph(left,228,!effectQuery.empty()?"No matching effects. Try a different name or clear the search.":addingEffects?"All available effects are already in My effects. Import a JSON package or GLSL transition to add more.":"Your effect library is empty. Choose Add effects to restore effects or import your own.",area,15,4);
    endScroll();paragraph(left,h-96,effectsStatus,area,11,3);
  }
  void importEffect(){
    try{
      auto definition=readEffectImport(importDraft);
      if(!runtime.renderer.makeCurrent(window.renderTarget()))throw std::runtime_error("Could not prepare the effect preview.");
      ShaderProgram validation;validation.create(transitionVertex,customTransitionFragment(definition.shader).c_str());
      auto next=effectLibrary;const auto id=addEffect(next,std::move(definition));saveEffectLibrary(next);effectLibrary=std::move(next);
      importError.clear();chooseEffectId(id);effectsStatus="Imported into My effects. Preview it, then Save to use it on your desktop.";
    }catch(const std::exception& e){importError=e.what();invalidate();}
  }
  void renderEffectImport(float left,float area,float w,float h){
    beginScroll(126,h-112,480);
    text(*root,left,128,"Import a custom effect",21,ink,area);
    paragraph(left,164,"Choose a Ballpaper effect JSON package or a GLSL transition file. The app copies it into your library after checking that it compiles.",area,13,3);
    rect(*root,left,232,area,38,rgbHex(appColours.palette.elevated),8);
    text(*root,left+12,243,importDraft.empty()?"Paste the file path here…":importDraft+"│",13,ink,area-24,TextEllipsize::Start);
    hit(left,232,area,38,[this]{replaceInput=true;invalidate();});
    paragraph(left,292,"GLSL effects use transition(vec2 uv), progress, getFromColor(uv) and getToColor(uv). See docs/custom-effects.md for the format and a working example.",area,12,4);
    if(!importError.empty())paragraph(left,378,importError,area,12,5);
    endScroll();
    button(left,h-60,110,"Cancel",[this]{importingEffect=false;effectMenu=true;invalidate();});
    button(w-192,h-60,162,"Import & preview",[this]{importEffect();},true);
  }
  void renderEffects(float left, float area, float w, float h) {
    if(importingEffect){renderEffectImport(left,area,w,h);return;}
    if(effectMenu){renderEffectLibrary(left,area,w,h);return;}
    const float contentHeight = std::max(h, 700.0F);
    beginScroll(116, h - 112, contentHeight - 106);
    text(*root, left, 123, "Preview only · Save makes this your default", 12, muted, area);
    button(left, 150, area - 88, effectName(transition.effect), [this] { effectMenu = !effectMenu; invalidate(); }, true);
    button(w - 110, 150, 36, "←", [this] { cycleEffect(-1); });
    button(w - 66, 150, 36, "→", [this] { cycleEffect(1); });
    button(left, 196, 128, transitionMotion(transition.effect) == TransitionMotion::Fixed ? "Fixed motion" : transitionMotion(transition.effect) == TransitionMotion::Falling ? "Falls down" : transition.effect == "vampire-blood-wash" ? (transition.direction == "up" ? "Up-right" : "Down-right") : "Direction: " + transition.direction, [this] { cycleDirection(); });
    text(*root, left + 142, 207, "Duration", 13, ink, area - 374);
    button(w - 228, 196, 34, "−", [this] { adjustDuration(-100); });
    text(*root, w - 184, 207, std::to_string(transition.duration) + " ms", 13, ink, 110);
    button(w - 64, 196, 34, "+", [this] { adjustDuration(100); });
    text(*root, left, 253, "Preview pause", 13, ink, area - 220);
    button(w - 228, 242, 34, "−", [this] { adjustInterval(-500); });
    text(*root, w - 184, 253, std::to_string(transition.interval / 1000) + (transition.interval % 1000 ? ".5 s" : ".0 s"), 13, ink, 110);
    button(w - 64, 242, 34, "+", [this] { adjustInterval(500); });
    const float previewHeight = contentHeight - 472;
    rect(*root, left, 288, area, previewHeight, rgbHex(appColours.palette.sidebar));
    auto node = std::make_unique<TransitionNode>(); previewNode = node.get();
    node->setPosition(left, 288); node->setSize(area, previewHeight); preview.paint(*node); contentParent().addChild(std::move(node));
    text(*root, left, contentHeight - 178, previewCaption, 12, muted, area);
    button(left, contentHeight - 148, 90, "Previous", [this] { stepPreview(-1); });
    button(left + 98, contentHeight - 148, 100, previewPlaying ? "Pause" : "Play", [this] { togglePreview(); }, previewPlaying);
    button(left + 206, contentHeight - 148, 90, "Next", [this] { stepPreview(1); });
    text(*root, left + 310, contentHeight - 137, "← → browse · Space pause", 10, muted, area - 310);
    endScroll();
    text(*root, left, h - 96, effectsStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { const auto start=transition.revealStart,duration=transition.revealDuration; transition = {}; transition.revealStart=start;transition.revealDuration=duration;changeEffectSettings(); });
    button(w - 278, h - 60, 100, "Revert", [this] { transition = savedTransition; changeEffectSettings(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveEffects(); }, true);
  }
  void renderAppearance(float left, float area, float w, float h) {
    const float coloursY=appearance.backdrop=="custom"?(editingBackdrop?662:620):554;
    beginScroll(116, h - 112, coloursY+(appearance.colourSource=="noctalia"?240:140));
    text(*root, left, 123, hasBackdropImage ? "Glass frosts the app backdrop image." : tintGlassFallback ? "Desktop blur unavailable · tinted glass keeps controls readable" : "Desktop blur available · strength follows compositor settings", 12, muted, area);
    text(*root, left, 161, "Background opacity", 14, ink, area - 230);
    button(w - 240, 150, 34, "−", [this] { changeOpacity(-5); });
    text(*root, w - 188, 161, std::to_string(static_cast<int>(std::round(appearance.opacity))) + "%", 14, ink, 100);
    button(w - 64, 150, 34, "+", [this] { changeOpacity(5); });
    rect(*root, left, 206, area, 4, rgbHex(appColours.palette.outline), 2);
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
    rect(*root, left, 370, area, 4, rgbHex(appColours.palette.outline), 2);
    rect(*root, left, 370, area * appearance.frosting / 100, 4, accent, 2);
    rect(*root, left + (area - 14) * appearance.frosting / 100, 365, 14, 14, ink, 7);
    text(*root, left, 407, "App backdrop", 14, ink, area);
    const float sourceWidth=(area-12)/3;
    for(int i=0;i<3;++i) {
      const std::array<std::string,3> sources{"none","desktop","custom"},labels{"None","Desktop wallpaper","Custom image"};
      button(left+i*(sourceWidth+6),440,sourceWidth,labels[i],[this,source=sources[i]]{chooseBackdrop(source);},appearance.backdrop==sources[i]);
    }
    std::string explanation=appearance.backdrop=="none"?"No backdrop image. Background opacity still controls the app's panel tint."
      :appearance.backdrop=="desktop"?"Follows the wallpaper applied by Ballpaper on this window's display. Videos use a still poster."
      :"An image just for this app. Browsing or applying wallpapers will not change it.";
    if(!backdropError.empty())explanation=backdropError;
    else if(appearance.backdrop=="desktop" && desktopBackdrop.empty())explanation="No applied wallpaper reported for this display. Choose Custom image for a wallpaper managed elsewhere.";
    paragraph(left,488,explanation,area,12,3);
    if(appearance.backdrop=="custom") {
      if(editingBackdrop) {
        button(left,554,area,backdropDraft.empty()?"Image path…":backdropDraft+"│",[this]{replaceInput=true;});
        button(left,600,110,checkingBackdrop?"Checking…":"Use image",[this]{useBackdropPath();});
        button(left+120,600,90,"Cancel",[this]{editingBackdrop=false;invalidate();});
      } else button(left,554,area,appearance.backdropPath.empty()?"Choose image… (I)":"Change image… "+appearance.backdropPath,[this]{beginBackdropPath();});
    }
    text(*root,left,coloursY,"Colour source",14,ink,area);
    button(left,coloursY+30,(area-8)/2,"Built-in",[this]{chooseColourSource("builtin");},appearance.colourSource=="builtin");
    button(left+(area+8)/2,coloursY+30,(area-8)/2,"Noctalia",[this]{chooseColourSource("noctalia");},appearance.colourSource=="noctalia");
    paragraph(left,coloursY+78,appColours.status,area,12,2);
    if(appearance.colourSource=="noctalia") {
      button(left,coloursY+124,area,connectingNoctalia?"Connecting…":"Connect / refresh Noctalia",[this]{connectNoctalia();});
      paragraph(left,coloursY+172,noctaliaConnectionStatus.empty()?"Uses Noctalia's application colours and light/dark mode. Your wallpaper and backdrop stay independent.":noctaliaConnectionStatus,area,12,3);
    }
    endScroll();
    text(*root, left, h - 96, appearanceStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { editingBackdrop=false;appearance = {}; previewAppearance(); });
    button(w - 278, h - 60, 100, "Revert", [this] { editingBackdrop=false;desktopBackdrop.clear();appearance = savedAppearance; refreshAppColours();updateAppBackdrop();refreshDesktopBackdrop();appearanceStatus = "Saved appearance restored."; invalidate(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveAppAppearance(); }, true);
  }
  void openLayerSettings() {
    editingBackdrop=false;
    libraryEffects = libraryReveal = viewMenu = false;
    appearanceTab = effectsTab = effectMenu = importingEffect = editingEffectSearch = false; selectorLibrary=true; selectorAdvanced=false;
    layerSettings = true; colors = about = editingPath = editingSearch = editingBorder = false;
    editingRole.clear(); invalidate();
  }
  int selectorIndex() const {return std::ranges::find(galleryIds,layerConfig.view)-galleryIds.begin();}
  std::string& selectorBorderColor() {return selectorIndex()==0?layerConfig.borderColor:layerConfig.layouts[selectorIndex()].borderColor;}
  std::string& selectorBorderRole() {return selectorIndex()==0?layerConfig.borderThemeRole:layerConfig.layouts[selectorIndex()].borderThemeRole;}
  void openBorderPicker(){
    refreshBorderTheme();borderReturnScroll=pageScroll;editingBorder=true;
    hexDraft=selectorBorderColor();borderRoleDraft=selectorBorderRole();borderHsv=hsvFromHex(hexDraft);replaceHex=true;invalidate();
  }
  void closeBorderPicker(){
    editingBorder=false;draggingColour=0;pageScroll=borderReturnScroll;scrollPage=pageId();invalidate();
  }
  bool commitBorderColour(){
    if(!borderRoleDraft.empty() && !validHex(hexDraft))hexDraft=selectorBorderColor();
    if(!validHex(hexDraft)){settingsStatus="Choose a colour or enter a complete #RRGGBB value.";invalidate();return false;}
    selectorBorderColor()=lower(hexDraft);selectorBorderRole()=borderRoleDraft;
    closeBorderPicker();settingsStatus="Border colour updated. Save to keep it.";return true;
  }
  void updateBorderColour(){
    if(draggingColour==1){borderHsv.saturation=std::clamp((px-colourPlane.x)/colourPlane.w,0.F,1.F);borderHsv.value=1-std::clamp((py+pageScroll-colourPlane.y)/colourPlane.h,0.F,1.F);}
    else if(draggingColour==2)borderHsv.hue=std::clamp((py+pageScroll-hueStrip.y)/hueStrip.h,0.F,.99999F);
    hexDraft=hsvToHex(borderHsv);replaceHex=true;invalidate();
  }
  void colourGradient(float x,float y,float w,float h,Color a,Color b,bool vertical=false){
    auto node=std::make_unique<RectNode>();node->setPosition(x,y);node->setSize(w,h);
    node->setStyle({.fillMode=FillMode::LinearGradient,.gradientDirection=vertical?GradientDirection::Vertical:GradientDirection::Horizontal,
      .gradientStops={{{0,a},{1,b},{1,b},{1,b}}}});contentParent().addChild(std::move(node));
  }
  void renderBorderPicker(float left,float area,float w,float h){
    button(left,126,area,"← Back to "+std::string(galleryNames[selectorIndex()])+" settings",[this]{closeBorderPicker();});
    beginScroll(174,h-112,570);
    const bool themed=!borderRoleDraft.empty();
    rect(*root,left,186,24,24,themed?accent:rgbHex(appColours.palette.outline),4);
    if(themed)text(*root,left+5,187,"✓",16,rgbHex(appColours.palette.onPrimary),20);
    text(*root,left+36,188,"Use theme colour",16,ink,area-36);
    hit(left,178,area,40,[this]{borderRoleDraft=borderRoleDraft.empty()?"primary":"";invalidate();});
    paragraph(left,232,themed?"Choose a theme role. The border follows that colour when your theme changes.":"Drag in the colour square for shade and saturation; use the rainbow strip for hue.",area,12,2);
    if(themed){
      const auto& theme=borderTheme();const float cell=(area-16)/3;
      for(std::size_t i=0;i<theme.colours.size();++i){const auto& swatch=theme.colours[i];const float x=left+(i%3)*(cell+8),y=278+(i/3)*64;
        rect(*root,x,y,cell,56,swatch.role==borderRoleDraft?rgbHex(appColours.palette.hover):rgbHex(appColours.palette.container),6);
        rect(*root,x+8,y+8,24,24,rgbHex(std::stoul(swatch.hex.substr(1),nullptr,16)),4);
        text(*root,x+40,y+10,swatch.label,12,ink,cell-44);text(*root,x+8,y+38,swatch.hex,10,muted,cell-16);
        hit(x,y,cell,56,[this,role=swatch.role]{borderRoleDraft=role;invalidate();});
      }
      paragraph(left,420,theme.source,area,12,2);
    }else{
      colourPlane={left,278,area-52,170,{}};hueStrip={w-62,278,32,170,{}};
      const auto full=hsvToHex({borderHsv.hue,1,1});
      colourGradient(left,278,area-52,170,rgbHex(0xffffff),rgbHex(std::stoul(full.substr(1),nullptr,16)));
      colourGradient(left,278,area-52,170,rgba(0,0,0,0),rgba(0,0,0,1),true);
      for(int i=0;i<6;++i){const auto a=hsvToHex({i/6.F,1,1}),b=hsvToHex({(i+1)/6.F,1,1});
        colourGradient(w-62,278+i*170.F/6,32,170.F/6+.2F,rgbHex(std::stoul(a.substr(1),nullptr,16)),rgbHex(std::stoul(b.substr(1),nullptr,16)),true);
      }
      const float cx=left+borderHsv.saturation*(area-52),cy=278+(1-borderHsv.value)*170;
      rect(*root,cx-5,cy-5,10,10,rgbHex(0xffffff),5);rect(*root,cx-3,cy-3,6,6,rgbHex(appColours.palette.sidebar),3);
      rect(*root,w-65,278+borderHsv.hue*170-2,38,4,rgbHex(0xffffff),1);
      button(left,462,area,"Hex (optional): "+hexDraft,[this]{replaceHex=true;invalidate();});
    }
    const auto sample=resolvedBorderColour(validHex(hexDraft)?hexDraft:selectorBorderColor(),borderRoleDraft);
    rect(*root,left,514,area,44,rgbHex(std::stoul(sample.substr(1),nullptr,16)),8);
    rect(*root,left+3,517,area-6,38,rgbHex(appColours.palette.container),6);text(*root,left+14,527,"Border preview",13,ink,area-28);
    endScroll();
    text(*root,left,h-96,validHex(hexDraft)?"Preview only · Use colour, then Save the layout":"Choose a colour or enter a complete #RRGGBB value.",11,muted,area);
    button(left,h-60,110,"Cancel",[this]{closeBorderPicker();});
    button(w-192,h-60,162,"Use colour",[this]{commitBorderColour();},true);
  }
  void chooseSelectorLayout(int index) {
    layerConfig.view=galleryIds[index];settingsRow=0;pageScroll=0;editingBorder=false;selectorLibrary=false;selectorAdvanced=false;placementTool=PlacementTool::Move;
    settingsStatus=index==7?"Widths and reach are automatic. Gap 0 joins the slices.":"Editing "+std::string(galleryNames[index])+" only. Save to keep changes.";invalidate();
  }
  void cycleSelectorLayout(int direction) {chooseSelectorLayout((selectorIndex()+direction+static_cast<int>(galleryIds.size()))%galleryIds.size());}
  struct SelectorRow {std::string label,value;bool color=false;std::function<void(int)> adjust;};
  std::string selectorSection(const SelectorRow& row, int index) const {
    if (index == 0) return "Layout & geometry";
    if (row.label == "Border width") return "Borders";
    if (row.label == "Departure effect") return "Layer departure";
    if (row.label == "Preview size") return "Selected card (orange)";
    return {};
  }
  bool visualSetting(const std::string& label) const {
    return label=="Band height" || label=="Band position" || label=="Card width" || label=="Card height" || label=="Aim angle"
      || label=="Ring width" || label=="Ring height" || label=="Spread" || label.starts_with("Distance from")
      || label=="Slice angle" || label=="Perspective angle" || label=="Curve angle" || label=="Card tilt";
  }
  float selectorRowY(int index) {
    const auto rows=selectorRows();float y=selectorAdvanced?182:332+placementHeight(window.width()-246);
    for(int i=0;i<=index && i<static_cast<int>(rows.size());++i){
      if(!selectorAdvanced && visualSetting(rows[i].label))continue;
      if(!selectorSection(rows[i],i).empty())y+=32;
      if(i==index)return y;
      y+=88;
    }
    return y;
  }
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
        rows.push_back({"Aim angle",std::to_string(static_cast<int>(std::round(fanDirectionDegrees(s))))+"°",false,[p=&s](int d){p->fanRotation=std::fmod(p->fanRotation+d*5+360.F,360.F);}});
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
    rows.push_back({"Border colour",selectorBorderRole().empty()?"Choose colour…":"Theme · "+selectorBorderRole(),true,[this](int){openBorderPicker();}});
    rows.push_back({"Departure effect",std::string(departureLabels[std::ranges::find(departureEffects,s.departureEffect)-departureEffects.begin()]),false,[p=&s](int d){
      const int count=departureEffects.size();
      const int index=std::ranges::find(departureEffects,p->departureEffect)-departureEffects.begin();
      p->departureEffect=departureEffects[(index+d+count)%count];
    }});
    rows.push_back({"Departure duration",std::to_string(s.departureDuration)+" ms",false,[p=&s.departureDuration](int d){*p=std::clamp(*p+d*100,500,10000);}});
    rows.push_back({"Fullscreen hold",std::to_string(s.fullscreenHold)+" ms",false,[p=&s.fullscreenHold](int d){*p=std::clamp(*p+d*100,0,3000);}});
    if(hasPreviewCard(static_cast<GalleryView>(index))) {
      rows.push_back({"Preview size",s.separatePreview?"Independent":"Same as cards",false,[p=&s](int){p->separatePreview=!p->separatePreview;}});
      rows.push_back({"Preview width",std::to_string(static_cast<int>(s.previewWidth))+"%",false,[p=&s](int d){p->separatePreview=true;p->previewWidth=std::clamp(p->previewWidth+d*2,10.F,90.F);}});
      rows.push_back({"Preview height",std::to_string(static_cast<int>(s.previewHeight))+"%",false,[p=&s](int d){p->separatePreview=true;p->previewHeight=std::clamp(p->previewHeight+d*2,10.F,100.F);}});
      rows.push_back({"Preview aspect",s.previewAspect=="display"?"Monitor":s.previewAspect=="free"?"Free":s.previewAspect,false,[p=&s](int d){
        const std::array<std::string,3> ratios{"free","16:9","display"};
        p->previewAspect=ratios[(std::ranges::find(ratios,p->previewAspect)-ratios.begin()+d+3)%3];p->separatePreview=true;
      }});
    }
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
      layerConfig.borderThemeRole=defaults.borderThemeRole;
    } else layerConfig.layouts[selectorIndex()]=defaultLayoutStyle(static_cast<GalleryView>(selectorIndex()));
    editingBorder=false;settingsRow=0;pageScroll=0;settingsStatus="This layout's defaults restored. Save to keep them.";invalidate();
  }
  void saveLayerSettings(bool preview) {
    if (busy) return;
    try {
      if (editingBorder && !commitBorderColour())return;
      layerConfig.directory = directory.string(); saveLayerConfig(layerConfig); savedLayerView=layerConfig.view;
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
    if(editingBorder){renderBorderPicker(left,area,w,h);return;}
    if(selectorLibrary){renderPickerLibrary(left,area,w,h);return;}
    button(left,126,140,"← Picker library",[this]{selectorLibrary=true;invalidate();});
    text(*root,left+156,135,std::string(galleryNames[selectorIndex()]),18,ink,area-302);
    button(w-170,126,140,selectorAdvanced?"Visual placement":"Fine controls",[this]{selectorAdvanced=!selectorAdvanced;invalidate();},false);
    auto rows=selectorRows();settingsRow=std::clamp(settingsRow,0,static_cast<int>(rows.size())-1);
    beginScroll(174,h-112,selectorRowY(rows.size()-1)+92);
    if(!selectorAdvanced)renderPlacement(left,area);
    for(int i=0;i<static_cast<int>(rows.size());++i){
      const auto& row=rows[i];if(!selectorAdvanced && visualSetting(row.label))continue;
      const float y=selectorRowY(i);const auto section=selectorSection(row,i);
      if(!section.empty())text(*root,left,y-26,section,12,accent,area);
      text(*root,left,y+10,row.label,13,settingsRow==i?accent:ink,area-260);
      if(row.color){
        rect(*root,w-246,y+7,24,24,rgbHex(std::stoul(resolvedBorderColour(selectorBorderColor(),selectorBorderRole()).substr(1),nullptr,16)),4);
        button(w-212,y,182,row.value,[this,i]{adjustLayerSetting(i,1);},editingBorder);
      }else{
        button(w-270,y,32,"−",[this,i]{adjustLayerSetting(i,-1);});
        text(*root,w-228,y+10,row.value,12,ink,158);
        button(w-62,y,32,"+",[this,i]{adjustLayerSetting(i,1);});
      }
      paragraph(left,y+44,std::string(settingHelp(row.label)),area,12,2);
    }
    endScroll();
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
  void renderColors(float left, float area, float w, float h) {
    if (themeTargetsPage) {
      beginScroll(126, h - 112, 414);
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
      endScroll();
      text(*root, left, h - 96, status, 12, muted, area);

      button(w - 174, h - 60, 144, busy ? "Working…" : "Apply now", [this] { saveColors(true); }, true);
      return;
    }
    const float sampleY = palette.empty() ? 300 : 174 + ((colorRoles().size() + 1) / 2) * 52 + 20;
    beginScroll(126, h - 112, sampleY + 112);
    button(left, 126, 112, colorMode == "dark" ? "Dark palette" : "Light palette", [this] {
      colorMode = colorMode == "dark" ? "light" : "dark"; editingRole.clear();
      if (!palette.empty()) selectPaletteMode(palette, colorMode);
      invalidate();
    });
    button(left + 122, 126, area - 270, scheme, [this] {
      const std::vector<std::string> choices{"comfort", "classic", "neon", "monochrome"};
      auto it = std::find(choices.begin(), choices.end(), scheme);
      scheme = it == choices.end() || ++it == choices.end() ? choices.front() : *it; invalidate();
    });
    button(w - 168, 126, 138, "Generate", [this] { generateColors(); });
    text(*root, left, 174, !palette.empty() ? "Editing palette from " + fs::path(palette.value("wallpaper", "")).filename().string() :
      filtered.empty() ? "Select a wallpaper in Local library to generate a palette." : "Generate from " + items[filtered[selected]].name, 12, muted, area);
    if (palette.empty()) {
      text(*root, left, 210, "Give your desktop a colour story.", 24, ink, area);
      text(*root, left, 258, "Generate a palette, edit its roles, then choose your theme targets.", 14, muted, area);
    } else {
      const auto roles = colorRoles();
      const float cell = (area - 16) / 2;
      for (std::size_t i = 0; i < roles.size(); ++i) {
        const auto role = roles[i];
        const auto hex = palette["colors"][role][colorMode]["color"].get<std::string>();
        const float x = left + (i % 2) * (cell + 16), y = 210 + (i / 2) * 52;
        rect(*root, x, y, cell, 44, role == editingRole ? rgbHex(appColours.palette.hover) : rgbHex(appColours.palette.container), 8);
        rect(*root, x + 10, y + 8, 28, 28, rgbHex(std::stoul(hex.substr(1), nullptr, 16)), 6);
        std::string label = role; std::replace(label.begin(), label.end(), '_', ' ');
        text(*root, x + 48, y + 4, label, 12, ink, cell - 58);
        text(*root, x + 48, y + 24, hex, 10, muted, cell - 58);
        hit(x, y, cell, 44, [this, role, hex] {
          editingRole = role; hexDraft = hex; replaceHex = true; pageScroll = scrollLimit; invalidate();
        });
      }
      if (!editingRole.empty()) {
        rect(*root, left, sampleY + 36, area, 60, rgbHex(appColours.palette.container), 10);
        text(*root, left + 14, sampleY + 44, editingRole + " · " + colorMode, 11, muted, area - 225);
        text(*root, left + 14, sampleY + 66, hexDraft + "│", 18, ink, area - 225);
        button(w - 228, sampleY + 46, 92, "Reset", [this] {
          if (generated.contains("colors") && generated["colors"].contains(editingRole)) {
            hexDraft = generated["colors"][editingRole][colorMode]["color"].get<std::string>();
            setPaletteRole(palette, editingRole, colorMode, hexDraft);
            paletteDraft = true;
          }
          invalidate();
        });
        button(w - 128, sampleY + 46, 98, "Update", [this] {
          try { setPaletteRole(palette, editingRole, colorMode, hexDraft); paletteDraft = true; editingRole.clear(); status = "Colour updated. Save or apply to keep your edits."; }
          catch (const std::exception& e) { status = e.what(); }
          invalidate();
        }, true);
      } else {
        auto roleColor = [&](const char* role, unsigned fallback) {
          if (!palette["colors"].contains(role)) return rgbHex(fallback);
          return rgbHex(std::stoul(palette["colors"][role][colorMode]["color"].get<std::string>().substr(1), nullptr, 16));
        };
        rect(*root, left, sampleY + 36, area, 60, roleColor("color0", 0x20252c), 10);
        text(*root, left + 16, sampleY + 52, "A preview of your atmosphere", 17, roleColor("color15", 0xffffff), area - 150);
        rect(*root, w - 150, sampleY + 50, 104, 32, roleColor("color4", 0xeac59b), 8);
        text(*root, w - 136, sampleY + 56, "Make it yours", 11, roleColor("color0", 0x101319), 90);
      }
    }
    endScroll();
    text(*root, left, h - 96, status, 12, muted, area);
    button(w - 346, h - 60, 160, "Save palette", [this] { saveColors(false); });
    button(w - 174, h - 60, 144, "Apply theme", [this] { themeTargetsPage = true; editingRole.clear(); invalidate(); }, true);
  }

  bool galleryActive() const { return !layerSettings && !colors && !about; }
  LayoutStyle galleryStyle(GalleryView view) const {
    auto style=layerConfig.layouts[static_cast<int>(view)];
    if(view==GalleryView::Slices){style.borderColor=layerConfig.borderColor;style.borderThemeRole=layerConfig.borderThemeRole;style.borderWidth=layerConfig.borderWidth;}
    return style;
  }
  void setGalleryView(GalleryView view) {
    layerSettings = colors = about = editingBorder = libraryEffects = libraryReveal = false;
    gallery.preview = false; gallery.style=galleryStyle(view);gallery.setView(view); gallery.select(selected,false);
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
  void saveLibraryTransition(std::function<void(TransitionConfig&)> change) {
    try {
      auto settings=loadTransitionConfig();
      change(settings);
      settings=resolveTransitionConfig(settings);
      saveTransitionConfig(settings);
      transition=savedTransition=settings;
      status="Saved · Shared by every layout in Library and Wallhaven.";
    } catch(const std::exception& e) { status=e.what(); }
    invalidate();
  }
  void renderLibraryEffects(float left,float area,float w,float h) {
    const auto& settings=savedTransition;
    const int columns=std::max(1,static_cast<int>((area-24)/210));
    std::vector<std::string> ids;
    for(const auto& effect:effectLibrary.effects)if(effect.enabled || effect.id==settings.effect)ids.push_back(effect.id);
    const int rows=(static_cast<int>(ids.size())+columns-1)/columns;
    rect(*root,left,218,area,h-370,rgbHex(appColours.palette.container),10);
    beginScroll(224,h-152,libraryReveal?552:390+rows*46);
    text(*root,left+12,230,libraryReveal?"Window reveal":"Wallpaper effect",17,ink,area-24);
    text(*root,left+12,260,"Shared by all Library and Wallhaven layouts · Saved immediately",11,muted,area-24);
    auto number=[&](float y,const std::string& label,int value,const std::string& unit,std::function<void(int)> change){
      text(*root,left+12,y+10,label,13,ink,area-220);
      button(w-228,y,34,"−",[change]{change(-1);});
      text(*root,w-184,y+10,std::to_string(value)+unit,13,ink,110);
      button(w-76,y,34,"+",[change]{change(1);});
    };
    if(libraryReveal) {
      number(294,"Reveal starts",settings.revealStart,"%",[this](int d){saveLibraryTransition([d](auto& c){c.revealStart=std::clamp(c.revealStart+d*5,0,100);});});
      text(*root,left+12,340,"0%: effect starts · 100%: effect finishes",12,muted,area-24);
      number(376,"Fade duration",settings.revealDuration," ms",[this](int d){saveLibraryTransition([d](auto& c){c.revealDuration=std::clamp(c.revealDuration+d*100,100,5000);});});
      text(*root,left+12,422,"Layer pickers use this fade after expansion and fullscreen hold.",12,muted,area-24);
      text(*root,left+12,450,"Reveal starts applies only to old-to-new wallpaper effects.",12,muted,area-24);
      button(left+12,492,150,"Reset window timing",[this]{saveLibraryTransition([](auto& c){c.revealStart=TransitionConfig{}.revealStart;c.revealDuration=TransitionConfig{}.revealDuration;});});
    } else {
      number(294,"Effect duration",settings.duration," ms",[this](int d){saveLibraryTransition([d](auto& c){c.duration=std::clamp(c.duration+d*100,100,5000);});});
      const auto motion=transitionMotion(settings.effect);
      if(motion==TransitionMotion::Cardinal || motion==TransitionMotion::Vertical)
        button(left+12,340,area-24,"Direction: "+settings.direction,[this,motion]{saveLibraryTransition([motion](auto& c){
          if(motion==TransitionMotion::Vertical)c.direction=c.direction=="up"?"down":"up";
          else c.direction=transitionDirections[(std::ranges::find(transitionDirections,c.direction)-transitionDirections.begin()+1)%4];
        });});
      else text(*root,left+12,350,motion==TransitionMotion::Falling?"Motion: falls down":"Motion: fixed choreography",12,muted,area-24);
      const float cell=(area-24-(columns-1)*8)/columns;
      for(int i=0;i<static_cast<int>(ids.size());++i) {
        const auto id=ids[i];
        button(left+12+(i%columns)*(cell+8),390+(i/columns)*46,cell,effectName(id),[this,id]{
          saveLibraryTransition([this,&id](auto& c){
            if(c.effect!=id){c.duration=effectLibrary.find(id)->duration;c.direction=defaultTransitionDirection(id);}
            c.effect=id;
          });
          libraryEffects=false;invalidate();
        },id==settings.effect);
      }
    }
    endScroll();
  }
  void renderGallery(float w,float h) {
    const float left = 216, area = w - left - 30;
    gallery.style=galleryStyle(gallery.view);
    const auto [displayWidth,displayHeight]=editorDisplay();gallery.displayAspect=displayWidth/displayHeight;
    gallery.setSize(area,h-376,layerConfig.angle,window.effectiveBufferScale());
    auto canvas=std::make_unique<GalleryNode>(gallery);galleryNode=canvas.get();
    canvas->setPosition(left,224);canvas->setSize(area,h-376);root->addChild(std::move(canvas));
    if(filtered.empty()) {
      text(*root,left,h*.45F,scanning?"Reading your collection…":"Choose your next wallpaper",23,ink,area);
      text(*root,left,h*.45F+40,remote?"Search Wallhaven above and press Enter.":"Choose a folder with images or videos to get started.",13,muted,area);
    }
    text(*root,left,59,editingPath?"Open saves this folder as the default for the app and layer picker.":remote?"SFW search · Downloads are saved to your library":directory.string(),10,muted,area);
    const float searchWidth = area - (remote && !editingPath ? 94 : 190);
    rect(*root,left,80,searchWidth,36,rgbHex(appColours.palette.container),10);
    text(*root,left+12,89,editingPath?pathDraft+"│":editingSearch?query+"│":query.empty()?(remote?"Search Wallhaven…":"Search wallpapers…"):query,13,editingSearch||editingPath?ink:muted,searchWidth-24,editingPath||editingSearch?TextEllipsize::Start:TextEllipsize::End);
    hit(left,80,searchWidth,36,[this]{if(!editingPath)editingSearch=true;invalidate();});
    if (!remote || editingPath) button(w-212,80,88,editingPath?"Cancel":"Folder…",[this]{if(editingPath){editingPath=false;invalidate();}else beginPath();});
    button(w-116,80,86,editingPath?"Open":remote?"Search":"Refresh",[this]{if(editingPath)openFolder();else if(remote)searchRemote();else rescan();});
    button(left,126,140,"View: "+std::string(galleryNames[static_cast<int>(gallery.view)])+" ▾",[this]{viewMenu=!viewMenu;libraryEffects=libraryReveal=false;invalidate();});
    button(left+148,126,area-312,effectName(savedTransition.effect)+" ▾",[this]{libraryEffects=!libraryEffects;libraryReveal=viewMenu=false;invalidate();},libraryEffects);
    button(w-186,126,156,"Window reveal ▾",[this]{libraryReveal=!libraryReveal;libraryEffects=viewMenu=false;invalidate();},libraryReveal);
    button(left,172,area-132,output=="*"?"All displays":output,[this]{nextOutput();});
    button(w-154,172,124,"Fit: "+mode,[this]{nextMode();});
    if(!filtered.empty()) {
      const auto& item=items[filtered[selected]];
      const bool video=isVideo(item.path);
      text(*root,left,h-142,item.name,18,ink,area);
      if(video){
        button(left,h-110,90,paused?"Resume":"Pause",[this]{paused=!paused;playback("pause",paused);},false,28);
        button(left+98,h-110,90,mutedAudio?"Unmute":"Mute",[this]{mutedAudio=!mutedAudio;playback("mute",mutedAudio);},false,28);
        button(left+196,h-110,100,"Vol "+std::to_string(volume),[this]{volume=volume>=100?0:volume+10;playback("volume",volume);},false,28);
      } else text(*root,left,h-108,std::to_string(selected+1)+" / "+std::to_string(filtered.size())+" · "+status,11,muted,area);
    } else text(*root,left,h-108,status,12,muted,area);
    button(left,h-64,36,"←",[this]{if(remote){if(remotePage>1)searchRemote(remotePage-1);}else navigateGallery(-1);});
    button(left+44,h-64,36,"→",[this]{if(remote){if(remotePage<remoteLastPage)searchRemote(remotePage+1);}else navigateGallery(1);});
    button(left+88,h-64,104,gallery.preview?"Back to view":"Preview",[this]{gallery.preview=!gallery.preview;invalidate();});
    button(w-174,h-64,144,busy?"Working…":remote?"Download + set":"Set wallpaper",[this]{apply();},true);
    text(*root,left,h-20,remote?"Page "+std::to_string(remotePage)+" of "+std::to_string(remoteLastPage)+" · ← → buttons change page":"Arrows browse · Enter applies · Space previews · 1–8 changes view",10,muted,area);
    if (viewMenu) {
      rect(*root,left,170,area,108,rgbHex(appColours.palette.container),10);
      const auto first = hits.size();
      const float cell = (area - 40) / 4;
      for (int i=0;i<static_cast<int>(galleryNames.size());++i)
        button(left+8+(i%4)*(cell+8),178+(i/4)*46,cell,std::string(galleryNames[i]),
          [this,i]{viewMenu=false;setGalleryView(static_cast<GalleryView>(i));},static_cast<int>(gallery.view)==i);
      std::rotate(hits.begin(),hits.begin()+first,hits.end());
    }
    if(libraryEffects || libraryReveal)renderLibraryEffects(left,area,w,h);
    if(gallery.moving())window.requestFrameTick();
  }
  void navigation(float y, const std::string& label, std::function<void()> action, bool active) {
    if (active) rect(*root, 14, y, 160, 38, rgbHex(appColours.palette.hover), 8);
    else if (pointerInside && px >= 14 && px < 174 && py >= y && py < y + 38)
      rect(*root, 14, y, 160, 38, rgbHex(appColours.palette.container), 8);
    if (active) rect(*root, 14, y + 10, 3, 18, accent, 1);
    text(*root, 28, y + 10, label, 13, active ? ink : muted, 140);
    hit(14, y, 160, 38, [this, action=std::move(action)] {
      editingBackdrop=false;
      libraryEffects = libraryReveal = false;
      viewMenu = editingPath = editingSearch = editingBorder = importingEffect = editingEffectSearch = false; hoveredEffect.clear();
      editingRole.clear(); action();
    });
  }

  bool tintGlassFallback = false;
  void rebuild() {
    dirty = false; hits.clear(); controls.clear(); controlBounds.clear(); previewNode = nullptr; galleryNode=nullptr;
    scrollContent = nullptr; scrollLimit = 0; placementBounds={};colourPlane={};hueStrip={}; effectCards.clear();effectTileNodes.clear();
    const auto currentPage = pageId();
    if (scrollPage != currentPage) { pageScroll = 0; draggingScroll = false; scrollPage = currentPage; }
    if (!effectsActive()) previewTimer.stop();
    if (!layerSettings || !effectsTab) preview.clear();
    window.setSceneRoot(nullptr);
    root = std::make_unique<RectNode>();
    const float w = window.width(), h = window.height(), left = 216, area = w - left - 30;
    root->setSize(w, h); root->setStyle({.fillMode = FillMode::None}); root->setClipChildren(true);
    const float opacity = appearance.opacity / 100;
    bool hasWallpaper = false;
    if (appearance.backdrop!="none" && appBackdrop.ready()) {
        TransitionNode source;appBackdrop.paint(source);
        auto image = std::make_unique<Image>();
        image->setSize(w, h); image->setFit(ImageFit::Cover); image->setOpacity(opacity);
        const auto shade = withAlpha(rgbHex(appColours.palette.surface), .45F);
        image->setScrim({.stops = {{{0, shade}, {.33F, shade}, {.66F, shade}, {1, shade}}}, .enabled = true});
        image->setExternalTexture(window.renderTarget().renderer(),source.current);
        root->addChild(std::move(image)); hasWallpaper = true;
    }
    auto backdrop = [&](float x, float width, unsigned color) {
      auto fill = rgbHex(color); fill.a = opacity;
      auto* node = rect(*root, x, 0, width, h, fill);
      node->setStyle({.fill = fill, .noAa = true});
    };
    // Adjacent panels avoid stacking alpha: the sidebar and body have the same chosen opacity.
    if (!hasWallpaper) { backdrop(0, 188, appColours.palette.sidebar); backdrop(188, w - 188, appColours.palette.surface); }
    hasBackdropImage=hasWallpaper;
    tintGlassFallback=!hasWallpaper && !runtime.connection.extension<CompositorBlur>().supported();
    window.setOpaque(appearance.opacity == 100 && !hasWallpaper);
    rect(*root, 24, 26, 32, 32, accent, 10); text(*root, 34, 29, "B", 21, rgbHex(appColours.palette.onPrimary));
    text(*root, 68, 30, "Ballpaper", 23, ink);
    text(*root, 26, 88, "WALLPAPERS", 10, muted, 150);
    navigation(110,"Library",[this]{if(remote)localLibrary();else{layerSettings=colors=about=false;invalidate();}},galleryActive()&&!remote);
    navigation(154,"Wallhaven",[this]{if(remote){layerSettings=colors=about=false;invalidate();}else{query.clear();searchRemote();}},galleryActive()&&remote);
    navigation(198,"Colours",[this]{theme();},colors);
    text(*root, 26, 266, "CUSTOMISE", 10, muted, 150);
    navigation(288,"Layer picker",[this]{openLayerSettings();},layerSettings&&!appearanceTab&&!effectsTab);
    navigation(332,"Effects",[this]{openEffects();},layerSettings&&effectsTab);
    navigation(376,"Appearance",[this]{openLayerSettings();appearanceTab=true;invalidate();},layerSettings&&appearanceTab);
    navigation(h-64,"About",[this]{about=true;colors=layerSettings=editingBorder=false;editingRole.clear();invalidate();},about);
    const std::string title = galleryActive() ? (remote ? "Wallhaven" : "Library") : colors ? "Colours" : about ? "About Ballpaper" : appearanceTab ? "Appearance" : effectsTab ? "Wallpaper effects" : editingBorder?"Border colour":"Layer picker";
    text(*root,left,27,title,23,ink,area-110);
    button(w-116,22,38,window.fullscreen()?"↙":"↗",[this]{window.toggleFullscreen();});
    button(w-68,22,38,"×",[this]{running=false;});
    if(galleryActive()){renderGallery(w,h);window.setSceneRoot(root.get());return;}
    if (layerSettings) {
      if (effectsTab) {
        button(left,80,140,"My effects",[this]{effectMenu=true;addingEffects=importingEffect=editingEffectSearch=false;effectQuery.clear();invalidate();},effectMenu&&!addingEffects&&!importingEffect);
        button(left+150,80,140,"Edit effect",[this]{effectMenu=importingEffect=editingEffectSearch=false;closeEffectMenu();},!effectMenu&&!importingEffect);
      } else text(*root,left,84,appearanceTab?"How Ballpaper looks on your desktop.":editingBorder?"Choose a custom colour or follow your theme.":selectorLibrary?"Choose a layout, then arrange it on your screen.":"Arrange this picker visually, then save it for your hotkey.",13,muted,area);
      if (effectsTab) renderEffects(left, area, w, h);
      else if (appearanceTab) renderAppearance(left, area, w, h);
      else renderLayerSettings(left, area, w, h);
      window.setSceneRoot(root.get()); return;
    }
    if (colors) {
      button(left,80,126,"Palette",[this]{themeTargetsPage=false;invalidate();},!themeTargetsPage);
      button(left+136,80,168,"Theme targets",[this]{themeTargetsPage=true;editingRole.clear();invalidate();},themeTargetsPage);
      renderColors(left, area, w, h); window.setSceneRoot(root.get()); return;
    }
    beginScroll(116,h-40,366);
    text(*root,left,160,"Ballpaper / native Wayland",25,ink,area);
    text(*root,left,212,"Inspired by skwd-wall, by liixini. MIT-licensed reference.",14,muted,area);
    text(*root,left,248,"Native UI components: Noctalia Authors, MIT.",14,muted,area);
    text(*root,left,284,"C++ · Wayland · EGL · no Qt or GTK",14,accent,area);
    text(*root,left,322,"Eight views. One library. Your atmosphere.",18,ink,area);
    endScroll();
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
      "Z/X browse left/right; Ctrl+L changes folder; Ctrl+F searches; F2 selector settings; F3 appearance; F4 effects.\n";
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
