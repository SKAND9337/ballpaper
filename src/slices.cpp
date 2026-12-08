#include "slices.h"
#include "slice_node.h"
#include "background.h"
#include "core/deferred_call.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <iostream>
#include <numeric>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace papers {
namespace {
// A selection is a wallpaper identity, shared by keyboard and pointer input.
// Animation never changes selection; only explicit input advances the carousel.
class Slices {
public:
  Slices(std::vector<Item> library, std::string output, LayerConfig config, ApplyWallpaper apply)
      : items(std::move(library)), target(std::move(output)), config(std::move(config)), applyWallpaper(std::move(apply)),
        surface(runtime.connection, findOutput(), true) {
    order.resize(items.size()); std::iota(order.begin(), order.end(), 0);
    root.setStyle({.fill = {0, 0, 0, 0}, .border = {0, 0, 0, 0}, .fillMode = FillMode::None}); root.setClipChildren(true);
    surface.setRenderContext(&runtime.renderer); surface.setSceneRoot(&root);
    surface.holdFirstFrameUntil([this] {
      return !panels.empty() && std::ranges::all_of(panels, [](const auto& panel) { return panel->loaded; });
    });
    surface.setConfigureCallback([this](auto, auto) {
      if (panels.empty()) rebuild(); else layout(true);
    });
    surface.setScaleChangedCallback([this](float) { rebuild(); });
    surface.setOutputChangedCallback([this](wl_output* output) {
      if (const auto* info = runtime.connection.findOutputByWl(output)) target = info->connectorName;
    });
    surface.setFrameTickCallback([this](float elapsed) { animate(elapsed); });
    runtime.connection.setKeyboardEventCallback([this](const KeyboardEvent& event) { keyboard(event); });
    runtime.connection.setPointerEventCallback([this](const PointerEvent& event) { pointer(event); });
    if (!surface.initialize()) throw std::runtime_error("This compositor cannot create a wallpaper selection layer");
  }
  ~Slices() {
    alive = false;
    if (worker.valid()) worker.wait();
    runtime.connection.setKeyboardEventCallback({}); runtime.connection.setPointerEventCallback({});
    surface.setSceneRoot(nullptr); releasePanels();
  }
  void run() { runtime.run([this] { return running && surface.isRunning(); }); }
private:
  struct Panel {
    std::size_t item;
    SliceNode* node = nullptr;
    ImageDecodeRequest request;
    AsyncTextureCache::ReadySubscription subscription;
    bool loaded = false;
    float width = 0, desired = 0, center = 0, destination = 0;
    int slot = 0;
  };
  Runtime runtime;
  std::vector<Item> items;
  std::vector<std::size_t> order;
  std::string target;
  LayerConfig config;
  ApplyWallpaper applyWallpaper;
  BackgroundSurface surface;
  RectNode root;
  std::vector<std::unique_ptr<Panel>> panels;
  std::size_t selected = 0;
  std::atomic_bool alive = true;
  bool running = true, busy = false;
  std::future<void> worker;
  std::uint32_t pointerSerial = 0;
  double wheel = 0;
  float bandHeight = 0, bandTop = 0, slope = 0;
  int hoverZone = 99;
  bool pointerOnSlice = false;

  wl_output* findOutput() {
    if (target.empty()) return nullptr; // Compositor chooses the active output.
    for (const auto& output : runtime.connection.outputs()) if (output.connectorName == target) return output.output;
    throw std::runtime_error("Output not found: " + target);
  }
  void releasePanels() {
    for (auto& panel : panels) { panel->subscription.disconnect(); runtime.textures.release(panel->request); }
    panels.clear();
    while (!root.children().empty()) root.removeChild(root.children().back().get());
  }
  void rebuild() {
    if (order.empty()) { running = false; std::cerr << "papers: No decodable wallpapers in this folder\n"; return; }
    auto previous = std::move(panels);
    // Keep old requests alive while acquiring replacements, including across wrapping.
    const auto count = std::min<std::size_t>(5, order.size());
    const int half = static_cast<int>(count / 2);
    const auto position = std::find(order.begin(), order.end(), selected) - order.begin();
    const int n = static_cast<int>(order.size());
    for (int slot = -half; slot <= half; ++slot) {
      auto panel = std::make_unique<Panel>(); panel->slot = slot;
      panel->item = order[(position + n + slot) % n];
      auto node = std::make_unique<SliceNode>(); panel->node = node.get();
      node->style = config; node->setZIndex(slot == 0 ? 1 : 0);
      root.addChild(std::move(node));
      auto old = std::find_if(previous.begin(), previous.end(), [&](const auto& p) { return p->item == panel->item; });
      if (old != previous.end()) { panel->center = (*old)->center; panel->width = (*old)->width; }
      panel->request = ImageDecodeRequest{.path = items[panel->item].path,
        .targetSize = static_cast<int>(std::clamp(surface.height() * surface.effectiveBufferScale() * 2.0F, 1024.0F, 4096.0F)), .mipmap = true};
      panel->request.generation = runtime.textures.generation(panel->request.path);
      runtime.textures.acquire(panel->request);
      auto* stable = panel.get();
      panel->subscription = runtime.textures.subscribeReady(panel->request, [this, stable](TextureHandle texture) {
        stable->loaded = true;
        if (texture.valid()) {
          stable->node->texture = texture; stable->node->markPaintDirty(); surface.requestRedraw();
        } else {
          const auto failed = stable->item;
          std::cerr << "papers: Skipping unreadable wallpaper: " << items[failed].path << '\n';
          DeferredCall::callLater([this, failed] {
            if (!alive) return;
            std::erase(order, failed);
            if (!order.empty() && selected == failed) selected = order.front();
            rebuild();
          });
        }
      });
      panels.push_back(std::move(panel));
    }
    for (auto& panel : previous) {
      panel->subscription.disconnect(); runtime.textures.release(panel->request); root.removeChild(panel->node);
    }
    layout(previous.empty()); runtime.textures.trimUnused(16);
  }
  void layout(bool immediate) {
    root.setSize(surface.width(), surface.height());
    bandHeight = surface.height() * config.height / 100;
    bandTop = (surface.height() - bandHeight) * config.position / 100;
    slope = std::tan(config.angle * 3.14159265F / 180);
    const float gap = config.gap * std::sqrt(1 + slope * slope);
    const float total = static_cast<float>(panels.size()) + 1.4F;
    const float small = std::max(1.0F, (surface.width() + std::abs(slope) * bandHeight - gap * (panels.size() - 1)) / total);
    const float large = small * 2.4F;
    for (auto& panel : panels) {
      const int slot = panel->slot;
      panel->desired = slot == 0 ? large : small;
      panel->destination = surface.width() / 2 + (slot == 0 ? 0 : (slot > 0 ? 1 : -1)
        * ((large + small) / 2 + gap + (std::abs(slot) - 1) * (small + gap)));
      // The expanded slice is always centred. Neighbours animate around that fixed anchor.
      if (immediate || slot == 0 || panel->width == 0) {
        panel->center = panel->destination; panel->width = panel->desired;
      }
    }
    surface.setInputRegion({{0, static_cast<int>(std::floor(bandTop)), static_cast<int>(surface.width()),
      static_cast<int>(std::ceil(bandTop + bandHeight) - std::floor(bandTop))}});
    place(); if (!immediate) surface.requestFrameTick();
  }
  void place() {
    for (auto& panel : panels) {
      const float extent = panel->width + std::abs(slope) * bandHeight;
      panel->node->setPosition(panel->center - extent / 2, bandTop);
      panel->node->setSize(extent, bandHeight);
      panel->node->sliceWidth = panel->width; panel->node->slope = slope; panel->node->markPaintDirty();
    }
    surface.requestRedraw();
  }
  void animate(float elapsed) {
    bool moving = false;
    const float fraction = 1.0F - std::exp(-std::clamp(elapsed, 1.0F, 50.0F) / 45.0F);
    for (auto& panel : panels) {
      auto approach = [&](float& current, float destination) {
        if (std::abs(destination - current) < 0.1F) current = destination;
        else { current += (destination - current) * fraction; moving = true; }
      };
      approach(panel->width, panel->desired); approach(panel->center, panel->destination);
    }
    place(); if (moving) surface.requestFrameTick();
  }
  void select(std::size_t item) {
    if (busy || item == selected) return;
    selected = item; rebuild();
  }
  void step(int direction) {
    if (order.empty()) return;
    const auto position = std::find(order.begin(), order.end(), selected) - order.begin();
    select(order[(position + order.size() + direction) % order.size()]);
  }
  void activate() {
    if (busy || order.empty()) return;
    if (target.empty()) { std::cerr << "papers: Waiting for the layer's display to be identified\n"; return; }
    const auto path = items[selected].path;
    const auto output = target;
    busy = true;
    worker = std::async(std::launch::async, [this, path, output] {
      std::string error;
      try { applyWallpaper(path, output, alive); }
      catch (const std::exception& e) { error = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, error] {
        if (!alive) return;
        busy = false;
        if (error.empty()) running = false;
        else std::cerr << "papers: " << error << '\n';
      });
    });
  }
  void keyboard(const KeyboardEvent& event) {
    if (!event.pressed || event.preedit) return;
    if (event.sym == XKB_KEY_Escape) { running = false; return; }
    if (event.sym == XKB_KEY_Return || event.sym == XKB_KEY_KP_Enter) { activate(); return; }
    if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Up) step(-1);
    if (event.sym == XKB_KEY_Right || event.sym == XKB_KEY_Down) step(1);
    hoverZone = 99;
    if (pointerSerial) runtime.connection.hideCursor(pointerSerial);
  }
  void pointer(const PointerEvent& event) {
    if (event.surface != surface.wlSurface()) return;
    if (event.type == PointerEvent::Type::Leave) { pointerOnSlice = false; hoverZone = 99; }
    if (event.type == PointerEvent::Type::Enter) pointerSerial = event.serial;
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      if (pointerSerial) runtime.connection.setCursorShape(pointerSerial, 1);
      pointerOnSlice = false;
      for (const auto& panel : panels) {
        if (sliceDistance(event.sx - panel->destination, event.sy - bandTop - bandHeight / 2,
              panel->desired, bandHeight, slope, config.radius) > 0) continue;
        pointerOnSlice = true;
        const int zone = panel->slot;
        const auto item = panel->item;
        if (zone != hoverZone) {
          hoverZone = zone; select(item);
        }
        break;
      }
      if (!pointerOnSlice) hoverZone = 99;
    }
    if (event.type == PointerEvent::Type::Button && event.pressed && event.button == BTN_LEFT && pointerOnSlice) activate();
    if (event.type == PointerEvent::Type::Axis) {
      wheel += event.axisValue;
      if (std::abs(wheel) >= 10) { step(wheel > 0 ? 1 : -1); wheel = 0; }
    }
  }
};
}
void runSlices(const fs::path& directory, const std::string& output, ApplyWallpaper apply) {
  auto config = loadLayerConfig();
  const auto folder = directory.empty() ? (config.directory.empty() ? defaultLibrary() : fs::path(config.directory)) : directory;
  auto items = scanLibrary(folder);
  if (items.empty()) throw std::runtime_error("No wallpapers found in " + folder.string());
  Slices slices(std::move(items), output, std::move(config), std::move(apply)); slices.run();
}
}
