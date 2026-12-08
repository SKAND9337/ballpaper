#include "slices.h"
#include "slice_node.h"
#include "carousel.h"
#include "gallery.h"
#include "background.h"
#include "core/deferred_call.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <iostream>
#include <numeric>
#include <linux/input-event-codes.h>
#include <wayland-client-protocol.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ballpaper {
namespace {
// A selection is a wallpaper identity, shared by keyboard and pointer input.
// Animation never changes selection; only explicit input advances the carousel.
class Slices {
public:
  Slices(std::vector<Item> library, std::string output, LayerConfig config, ApplyWallpaper apply)
      : items(std::move(library)), target(std::move(output)), config(std::move(config)), applyWallpaper(std::move(apply)),
        surface(runtime.connection, findOutput(), true) {
    gallery.layer = true;
    gallery.setView(static_cast<GalleryView>(std::ranges::find(galleryIds, this->config.view)-galleryIds.begin()));
    gallery.changed = [this] {
      if(galleryNode)galleryNode->markPaintDirty();
      surface.requestRedraw();
      if(gallery.moving())surface.requestFrameTick();
    };
    if(!sliceView())gallery.setItems(items);
    order.resize(items.size()); std::iota(order.begin(), order.end(), 0);
    root.setStyle({.fill = {0, 0, 0, 0}, .border = {0, 0, 0, 0}, .fillMode = FillMode::None}); root.setClipChildren(true);
    surface.setRenderContext(&runtime.renderer); surface.setSceneRoot(&root);
    surface.holdFirstFrameUntil([this] {
      return sliceView() ? !panels.empty() && readyAt(motion.position) : gallery.ready();
    });
    surface.setConfigureCallback([this](auto, auto) { rebuild(); });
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
    gallery.changed = {};
    alive = false;
    if (worker.valid()) worker.wait();
    runtime.connection.setKeyboardEventCallback({}); runtime.connection.setPointerEventCallback({});
    surface.setSceneRoot(nullptr); releasePanels();
  }
  SelectorExit run() { runtime.run([this] { return running && surface.isRunning(); }); return exit; }
  std::string viewId() const {return std::string(galleryIds[static_cast<int>(gallery.view)]);}
private:
  struct Panel {
    std::size_t item;
    SliceNode* node = nullptr;
    ImageDecodeRequest request;
    AsyncTextureCache::ReadySubscription subscription;
    bool loaded = false;
    float width = 0, center = 0;
    long long index = 0;
  };
  Runtime runtime;
  std::vector<Item> items;
  std::vector<std::size_t> order;
  std::string target;
  LayerConfig config;
  ApplyWallpaper applyWallpaper;
  BackgroundSurface surface;
  RectNode root;
  Gallery gallery{runtime.textures};
  GalleryNode* galleryNode = nullptr;
  float pointerX=0,pointerY=0,hoverX=-1000,hoverY=-1000;
  bool sliceView() const { return gallery.view==GalleryView::Slices; }
  void switchView(GalleryView view) {
    if(busy || gallery.view==view)return;
    releasePanels();galleryNode=nullptr;
    gallery.style=config.layouts[static_cast<int>(view)];gallery.setView(view);gallery.setItems(sliceView()?std::vector<Item>{}:items);
    gallery.select(selected,false);
    config.view=std::string(galleryIds[static_cast<int>(view)]);
    // Preserve the saved library/style when switching a session's layout.
    try {auto saved=loadLayerConfig();saved.view=config.view;saveLayerConfig(saved);}
    catch(const std::exception& e){std::cerr<<"ballpaper: "<<e.what()<<'\n';}
    const auto found=std::find(order.begin(),order.end(),selected);
    selection=found==order.end()?0:found-order.begin();motion={static_cast<double>(selection),0};
    if(sliceView() && !order.empty())selected=itemAt(selection);
    heldArrow=0;repeatingArrow=false;hoverZone=99;pointerOnSlice=false;
    hoverX=hoverY=-1000;rebuild();
  }
  std::vector<std::unique_ptr<Panel>> panels;
  std::size_t selected = 0;
  long long selection = 0;
  CarouselMotion motion;
  float small = 0, gap = 0;
  int half = 2, decodeSize = 1024;
  std::uint32_t heldArrow = 0;
  bool repeatingArrow = false;
  std::atomic_bool alive = true;
  bool running = true, busy = false;
  SelectorExit exit = SelectorExit::Closed;
  std::future<void> worker;
  std::uint32_t pointerSerial = 0;
  double wheel = 0;
  ScrollInput gridWheel;
  float bandHeight = 0, bandTop = 0, slope = 0;
  int hoverZone = 99;
  bool pointerOnSlice = false;

  wl_output* findOutput() {
    if (target.empty()) return nullptr; // Compositor chooses the active output.
    for (const auto& output : runtime.connection.outputs()) if (output.connectorName == target) return output.output;
    throw std::runtime_error("Output not found: " + target);
  }
  void releasePanels() {
    galleryNode = nullptr;
    for (auto& panel : panels) { panel->subscription.disconnect(); runtime.textures.release(panel->request); }
    panels.clear();
    while (!root.children().empty()) root.removeChild(root.children().back().get());
  }
  std::size_t itemAt(long long index) const {
    const auto count = static_cast<long long>(order.size());
    return order[(index % count + count) % count];
  }
  void rebuild() {
    if (order.empty()) { running = false; std::cerr << "ballpaper: No decodable wallpapers in this folder\n"; return; }
    root.setSize(surface.width(), surface.height());
    const auto& style=config.layouts[static_cast<int>(gallery.view)];
    gallery.style=style;
    bandHeight = surface.height() * (sliceView()?config.height:style.height) / 100;
    bandTop = (surface.height() - bandHeight) * (sliceView()?config.position:style.position) / 100;
    surface.setInputRegion({{0, static_cast<int>(std::floor(bandTop)), static_cast<int>(surface.width()),
      static_cast<int>(std::ceil(bandTop+bandHeight)-std::floor(bandTop))}});
    if(!sliceView()) {
      gallery.setSize(surface.width(),bandHeight,config.angle,surface.effectiveBufferScale());
      if(!galleryNode){auto node=std::make_unique<GalleryNode>(gallery);galleryNode=node.get();root.addChild(std::move(node));}
      galleryNode->setPosition(0,bandTop);galleryNode->setSize(surface.width(),bandHeight);
      galleryNode->markPaintDirty();surface.requestRedraw();
      if(gallery.moving())surface.requestFrameTick();
      return;
    }
    slope = std::tan(config.angle * 3.14159265F / 180);
    gap = config.gap * std::sqrt(1 + slope * slope);
    half = static_cast<int>(std::min<std::size_t>(5, order.size()) / 2);
    const int visible = half * 2 + 1;
    small = std::max(1.0F, (surface.width() + std::abs(slope) * bandHeight - gap * (visible - 1)) / (visible + 1.4F));
    const int size = static_cast<int>(std::clamp(std::max(bandHeight * 2,
      small * 2.4F + std::abs(slope) * bandHeight) * surface.effectiveBufferScale(), 512.0F, 4096.0F));
    if (size != decodeSize) { releasePanels(); decodeSize = size; }
    ensurePanels(motion.position);
    place();
    if (motion.moving(selection)) surface.requestFrameTick();
  }
  Panel* findPanel(long long index) const {
    for (const auto& panel : panels) if (panel->index == index) return panel.get();
    return nullptr;
  }
  void ensurePanels(double next) {
    // Decode further ahead of travel and prioritise nearby images. Preserve the
    // trailing cache so reversing direction does not immediately reload the same files.
    const auto first = static_cast<long long>(std::floor(std::min(next, motion.position))) - half - (selection < motion.position ? 6 : 2);
    const auto last = static_cast<long long>(std::ceil(std::max(next, motion.position))) + half + (selection > motion.position ? 6 : 2);
    std::vector<long long> missing;
    for (auto index = first; index <= last; ++index) if (!findPanel(index)) missing.push_back(index);
    std::sort(missing.begin(), missing.end(), [next](auto a, auto b) { return std::abs(a - next) < std::abs(b - next); });
    for (auto index : missing) {
      auto panel = std::make_unique<Panel>(); panel->index = index; panel->item = itemAt(index);
      auto node = std::make_unique<SliceNode>(); panel->node = node.get(); node->style = config;
      root.addChild(std::move(node));
      panel->request = ImageDecodeRequest{.path = items[panel->item].path, .targetSize = decodeSize, .mipmap = true};
      panel->request.generation = runtime.textures.generation(panel->request.path);
      runtime.textures.acquire(panel->request);
      auto* stable = panel.get();
      panel->subscription = runtime.textures.subscribeReady(panel->request, [this, stable](TextureHandle texture) {
        stable->loaded = texture.valid();
        if (texture.valid()) {
          stable->node->texture = texture; stable->node->markPaintDirty(); surface.requestRedraw();
          if (motion.moving(selection)) surface.requestFrameTick();
        } else {
          const auto failed = stable->item;
          DeferredCall::callLater([this, failed] {
            if (!alive || !sliceView() || std::find(order.begin(), order.end(), failed) == order.end()) return;
            std::cerr << "ballpaper: Skipping unreadable wallpaper: " << items[failed].path << '\n';
            std::erase(order, failed);
            releasePanels();
            if (!order.empty()) {
              auto found = std::find(order.begin(), order.end(), selected);
              selection = found == order.end() ? 0 : found - order.begin();
              selected = itemAt(selection); motion = {static_cast<double>(selection), 0};
            }
            rebuild();
          });
        }
      });
      panels.push_back(std::move(panel));
    }
    std::erase_if(panels, [&](auto& panel) {
      if (panel->index >= first && panel->index <= last) return false;
      panel->subscription.disconnect(); runtime.textures.release(panel->request); root.removeChild(panel->node);
      return true;
    });
    // Keep reversals warm without retaining hundreds of megabytes at large scales.
    const auto spare = std::clamp<std::size_t>((64 * 1024 * 1024) / (std::size_t(decodeSize) * decodeSize * 4), 2, 24);
    runtime.textures.trimUnused(spare);
  }
  bool readyAt(double position) const {
    const auto base = static_cast<long long>(std::floor(position));
    for (auto index = base - half - 1; index <= base + half + 2; ++index) {
      const auto geometry = carouselSlice(index, position, surface.width() / 2, small, gap);
      const float extent = geometry.width + std::abs(slope) * bandHeight;
      if (geometry.center + extent / 2 <= 0 || geometry.center - extent / 2 >= surface.width()) continue;
      const auto* panel = findPanel(index);
      if (!panel || !panel->loaded) return false;
    }
    return true;
  }
  void place() {
    for (auto& panel : panels) {
      const auto geometry = carouselSlice(panel->index, motion.position, surface.width() / 2, small, gap);
      panel->center = geometry.center; panel->width = geometry.width;
      const float extent = panel->width + std::abs(slope) * bandHeight;
      panel->node->setPosition(panel->center - extent / 2, bandTop);
      panel->node->setSize(extent, bandHeight);
      panel->node->sliceWidth = panel->width; panel->node->slope = slope; panel->node->markPaintDirty();
    }
    surface.requestRedraw();
  }
  void animate(float elapsed) {
    if(!sliceView()) {
      if(gallery.advance(elapsed)) {galleryNode->markPaintDirty();surface.requestRedraw();}
      if(gallery.moving())surface.requestFrameTick();
      return;
    }
    if (!motion.moving(selection)) return;
    ensurePanels(motion.position);
    // Move only toward a fully loaded resting position. This gives the spring room
    // to decelerate before missing content reaches the edge, rather than freezing there.
    long long available = selection;
    if (!readyAt(selection)) {
      const int direction = selection > motion.position ? 1 : -1;
      available = direction > 0 ? static_cast<long long>(std::floor(motion.position))
                                : static_cast<long long>(std::ceil(motion.position));
      for (auto candidate = available + direction; direction > 0 ? candidate <= selection : candidate >= selection; candidate += direction) {
        if (!readyAt(candidate)) break;
        available = candidate;
      }
    }
    auto next = motion; next.advance(available, elapsed);
    if (!readyAt(next.position)) {
      motion.velocity = 0;
      // A reversal can still be carrying velocity toward an unloaded edge. Retry
      // with the velocity cleared; later texture callbacks wake a genuinely blocked move.
      if (readyAt(available) && motion.position != available) surface.requestFrameTick();
      return;
    }
    motion = next; place();
    if (motion.moving(available)) surface.requestFrameTick();
  }
  void select(long long index) {
    if (busy || index == selection || order.size() < 2) return;
    selection = index; selected = itemAt(index);
    surface.requestFrameTick();
  }
  void gallerySelect(std::size_t index) {
    if(busy || items.empty())return;
    if(gallery.view==GalleryView::Fan)gallery.setHover({});
    if(index==selected && gallery.view!=GalleryView::Fan)return;
    selected=index;gallery.select(selected);surface.requestFrameTick();
  }
  void focusFromPointer(std::size_t index) {
    if(gallery.view!=GalleryView::Fan){gallerySelect(index);return;}
    if(busy || index>=items.size())return;
    selected=index;gallery.focus(index);
  }
  void step(int direction) {
    if(!sliceView()) {
      if(!items.empty())gallerySelect(gallery.navigationTarget(direction));
    } else if (!order.empty()) select(selection + direction);
  }
  void activate() {
    if (busy || order.empty()) return;
    if (target.empty()) { std::cerr << "ballpaper: Waiting for the layer's display to be identified\n"; return; }
    const auto path = items[selected].path;
    const auto output = target;
    busy = true;
    worker = std::async(std::launch::async, [this, path, output, picker=config.view] {
      std::string error;
      try { applyWallpaper(path, output, alive,picker); }
      catch (const std::exception& e) { error = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, error] {
        if (!alive) return;
        busy = false;
        if (error.empty()) running = false;
        else std::cerr << "ballpaper: " << error << '\n';
      });
    });
  }
  void keyboard(const KeyboardEvent& event) {
    if (event.preedit) return;
    if (!event.pressed) {
      if (heldArrow && event.key == heldArrow) {
        heldArrow = 0;
        if (repeatingArrow && !busy) {
          if(sliceView())select(motion.stopRepeating());
          else selected=gallery.stopRepeating();
          surface.requestFrameTick();
        }
        repeatingArrow = false;
      }
      return;
    }
    if (event.sym == XKB_KEY_F2 || event.sym == XKB_KEY_F3 || event.sym == XKB_KEY_F4) {
      if (!busy) {
        exit = event.sym == XKB_KEY_F4 ? SelectorExit::Effects : event.sym == XKB_KEY_F3 ? SelectorExit::Appearance : SelectorExit::Settings;
        running = false;
      }
      return;
    }
    if (event.sym == XKB_KEY_Escape) { running = false; return; }
    if (event.sym == XKB_KEY_Return || event.sym == XKB_KEY_KP_Enter) { activate(); return; }
    if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8){switchView(static_cast<GalleryView>(event.sym-XKB_KEY_1));return;}
    if(event.sym==XKB_KEY_g || event.sym==XKB_KEY_Tab){switchView(static_cast<GalleryView>((static_cast<int>(gallery.view)+1)%galleryIds.size()));return;}
    int direction = event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Up ? -1
      : event.sym == XKB_KEY_Right || event.sym == XKB_KEY_Down ? 1 : 0;
    if(!sliceView()) {
      if((gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex) && (event.sym==XKB_KEY_Up || event.sym==XKB_KEY_Down))direction*=gallery.columns();
      if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Page_Down)direction=(event.sym==XKB_KEY_Page_Up?-1:1)*gallery.capacity();
    }
    if (direction) {
      if (event.repeat) {
        if (heldArrow == event.key) {
          repeatingArrow = true;
          if(sliceView())select(carouselRepeatTarget(motion.position, direction));
          else gallerySelect(gallery.repeatTarget(direction));
        }
      } else {
        // Changing held direction also discards auto-repeat's short look-ahead.
        if (repeatingArrow) {
          if(sliceView())selection = static_cast<long long>(std::round(motion.position));
          else selected=gallery.stopRepeating();
        }
        heldArrow = event.key; repeatingArrow = false; step(direction);
      }
    }
    hoverZone = 99;
    if (pointerSerial) runtime.connection.hideCursor(pointerSerial);
  }
  void pointer(const PointerEvent& event) {
    if (event.surface != surface.wlSurface()) return;
    if(!sliceView()) {
      if(event.type==PointerEvent::Type::Enter)pointerSerial=event.serial;
      if(event.type==PointerEvent::Type::Leave){hoverX=hoverY=-1000;gallery.setHover({});return;}
      if(event.type==PointerEvent::Type::Enter || event.type==PointerEvent::Type::Motion) {
        pointerX=event.sx;pointerY=event.sy;
        if(pointerSerial)runtime.connection.setCursorShape(pointerSerial,1);
        // Mapping a layer under a stationary pointer is not a browse gesture.
        // In particular Niri delivers Enter immediately when the layer maps.
        if(event.type==PointerEvent::Type::Enter){hoverX=pointerX;hoverY=pointerY;return;}
        if(gallery.view==GalleryView::Fan) {
          if(!busy) {
            const auto hit=gallery.hit(pointerX,pointerY-bandTop);gallery.setHover(hit);
            if(hit)focusFromPointer(*hit);
          }
          hoverX=pointerX;hoverY=pointerY;
        } else if(!gallery.moving() && std::hypot(pointerX-hoverX,pointerY-hoverY)>8) {
          hoverX=pointerX;hoverY=pointerY;
          if(auto hit=gallery.hit(pointerX,pointerY-bandTop))gallerySelect(*hit);
        }
      }
      if(event.type==PointerEvent::Type::Button && event.pressed && event.button==BTN_LEFT) {
        if(auto hit=gallery.hit(pointerX,pointerY-bandTop)){focusFromPointer(*hit);activate();}
      }
      if(event.type==PointerEvent::Type::Axis && gallery.grid()) {
        if(event.axis!=0 || busy)return;
        hoverX=pointerX;hoverY=pointerY;
        const double lines=event.axisLines?event.axisLines:event.axisValue/((event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS)?40.0:15.0);
        const int rows=gridWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(rows){selected=gallery.scroll(rows);surface.requestFrameTick();}
        return;
      }
      if(event.type==PointerEvent::Type::Axis){wheel+=event.axisValue;if(std::abs(wheel)>=10){step(wheel>0?1:-1);wheel=0;}}
      return;
    }
    if (event.type == PointerEvent::Type::Leave) { pointerOnSlice = false; hoverZone = 99; }
    if (event.type == PointerEvent::Type::Enter) pointerSerial = event.serial;
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      if (pointerSerial) runtime.connection.setCursorShape(pointerSerial, 1);
      pointerOnSlice = false;
      // Latch a physical hover zone so animated slices cannot select themselves
      // repeatedly underneath a stationary (or slightly jittering) pointer.
      int zone = 99;
      const float atBandCenter = event.sx - slope * (event.sy - bandTop - bandHeight / 2);
      for (int slot = -half - 1; slot <= half + 1; ++slot) {
        const auto geometry = carouselSlice(slot, 0, surface.width() / 2, small, gap);
        if (std::abs(atBandCenter - geometry.center) <= (geometry.width + gap) / 2) { zone = slot; break; }
      }
      for (const auto& panel : panels) {
        if (!panel->loaded || sliceDistance(event.sx - panel->center, event.sy - bandTop - bandHeight / 2,
              panel->width, bandHeight, slope, config.radius) > 0) continue;
        pointerOnSlice = true;
        if (zone != hoverZone) { hoverZone = zone; select(panel->index); }
        break;
      }
      if (event.sy < bandTop || event.sy >= bandTop + bandHeight) hoverZone = 99;
    }
    if (event.type == PointerEvent::Type::Button && event.pressed && event.button == BTN_LEFT && pointerOnSlice) activate();
    if (event.type == PointerEvent::Type::Axis) {
      wheel += event.axisValue;
      if (std::abs(wheel) >= 10) { step(wheel > 0 ? 1 : -1); wheel = 0; }
    }
  }
};
}
SelectorExit runSlices(const fs::path& directory, const std::string& output, ApplyWallpaper apply, const std::string& view, std::string* activeView) {
  auto config = loadLayerConfig();
  if(!view.empty()){config.view=view;validateLayerConfig(config);}
  const auto folder = directory.empty() ? (config.directory.empty() ? defaultLibrary() : fs::path(config.directory)) : directory;
  auto items = scanLibrary(folder);
  if (items.empty()) throw std::runtime_error("No wallpapers found in " + folder.string());
  Slices slices(std::move(items), output, std::move(config), std::move(apply));
  const auto result=slices.run();if(activeView)*activeView=slices.viewId();return result;
}
}
