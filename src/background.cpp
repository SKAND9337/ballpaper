#include "background.h"
#include "wlr-layer-shell-client-protocol.h"
#include <algorithm>
#include <stdexcept>
#include <wayland-client.h>

namespace papers {
void BackgroundShell::onGlobal(wl_registry* registry, std::uint32_t name, std::string_view interface, std::uint32_t version) {
  if (interface == zwlr_layer_shell_v1_interface.name && !manager)
    manager = static_cast<zwlr_layer_shell_v1*>(wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, std::min(version, 4U)));
}
void BackgroundShell::releaseGlobals() {
  if (manager) {
    if (zwlr_layer_shell_v1_get_version(manager) >= 3) zwlr_layer_shell_v1_destroy(manager);
    else wl_proxy_destroy(reinterpret_cast<wl_proxy*>(manager));
    manager = nullptr;
  }
}
BackgroundSurface::BackgroundSurface(WaylandConnection& connection, wl_output* output, bool interactive)
    : Surface(connection), output(output), interactive(interactive) {}
BackgroundSurface::~BackgroundSurface() {
  if (layer) zwlr_layer_surface_v1_destroy(layer);
  destroySurface();
}
bool BackgroundSurface::initialize() {
  auto* shell = m_connection.extension<BackgroundShell>().manager;
  if (!shell || !createWlSurface()) return false;
  if (const auto* info = m_connection.findOutputByWl(output)) {
    setBufferScale(info->scale);
    setConfiguredScaleNumerator(info->configuredScaleNumerator);
  }
  if (output) m_connection.registerSurfaceOutput(m_surface, output);
  layer = zwlr_layer_shell_v1_get_layer_surface(shell, m_surface, output,
    interactive ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
    interactive ? "papers-slices" : "papers");
  if (!layer) return false;
  static const zwlr_layer_surface_v1_listener listener{
    .configure = [](void* data, zwlr_layer_surface_v1* layer, std::uint32_t serial, std::uint32_t w, std::uint32_t h) {
      auto& self = *static_cast<BackgroundSurface*>(data);
      zwlr_layer_surface_v1_ack_configure(layer, serial);
      if (w && h) {
        if (self.interactive) self.setInputRegion({{0, 0, static_cast<int>(w), static_cast<int>(h)}});
        self.onConfigure(w, h);
      }
    },
    .closed = [](void* data, zwlr_layer_surface_v1*) { static_cast<BackgroundSurface*>(data)->setRunning(false); }
  };
  zwlr_layer_surface_v1_add_listener(layer, &listener, this);
  zwlr_layer_surface_v1_set_anchor(layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM
    | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
  zwlr_layer_surface_v1_set_size(layer, 0, 0);
  zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
  zwlr_layer_surface_v1_set_keyboard_interactivity(layer, interactive
    ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
  if (!interactive) setInputRegion({});
  setOpaque(!interactive); setRunning(true);
  wl_surface_commit(m_surface);
  return true;
}
Background::Background(Runtime& runtime, wl_output* output) : runtime(runtime), surface(runtime.connection, output) {
  root.setStyle({.fill = rgbHex(0x101218)});
  root.setClipChildren(true);
  auto addGroup = [this](RectNode*& group, ImageNode*& child) {
    auto node = std::make_unique<RectNode>(); group = node.get();
    group->setStyle({.fill = rgbHex(0x101218)}); group->setClipChildren(true);
    auto picture = std::make_unique<ImageNode>(); child = picture.get(); group->addChild(std::move(picture));
    root.addChild(std::move(node));
  };
  addGroup(oldGroup, oldImage); addGroup(currentGroup, image); oldGroup->setOpacity(0);
  surface.setRenderContext(&runtime.renderer);
  surface.setSceneRoot(&root);
  surface.holdFirstFrameUntil([this] { return texture.valid(); });
  surface.setConfigureCallback([this](auto, auto) { layout(); });
  surface.setScaleChangedCallback([this](float) { layout(); });
  surface.setFrameTickCallback([this](float dt) {
    if (fade >= 1) return;
    fade = std::min(1.0F, fade + std::max(dt, 1.0F) / 300.0F);
    currentGroup->setOpacity(fade * fade * (3 - 2 * fade));
    surface.requestRedraw();
    if (fade < 1) surface.requestFrameTick();
    else {
      oldGroup->setOpacity(0); oldImage->setTextureId(TextureId{});
      if (previous) { this->runtime.textures.release(*previous); previous.reset(); }
      this->runtime.textures.trimUnused();
    }
  });
  if (!surface.initialize()) throw std::runtime_error("Compositor does not provide a usable background layer surface");
}
Background::~Background() {
  subscription.disconnect();
  surface.setSceneRoot(nullptr);
  if (pending) runtime.textures.release(*pending);
  if (active) runtime.textures.release(*active);
  if (previous) runtime.textures.release(*previous);
}
void Background::apply(const std::string& path, const std::string& fit, std::function<void(bool)> completion) {
  cancelPending();
  pending = ImageDecodeRequest{.path = path, .targetSize = 0, .mipmap = true};
  pending->generation = runtime.textures.generation(path);
  runtime.textures.acquire(*pending);
  subscription = runtime.textures.subscribeReady(*pending, [this, fit, completion = std::move(completion)](TextureHandle handle) {
    if (!handle.valid()) {
      runtime.textures.release(*pending); pending.reset(); completion(false); return;
    }
    if (previous) { runtime.textures.release(*previous); previous.reset(); }
    if (active) {
      previous = std::move(active); oldTexture = texture; oldMode = mode;
      oldImage->setTextureId(oldTexture.id); oldImage->setTextureSize(oldTexture.width, oldTexture.height);
      oldGroup->setOpacity(1); fade = 0; currentGroup->setOpacity(0); surface.requestFrameTick();
    } else { fade = 1; currentGroup->setOpacity(1); }
    active = std::move(pending); pending.reset(); texture = handle; mode = fit;
    image->setTextureId(texture.id); image->setTextureSize(texture.width, texture.height);
    layout(); surface.requestRedraw(); completion(true);
  });
}
void Background::cancelPending() {
  subscription.disconnect();
  if (pending) { runtime.textures.release(*pending); pending.reset(); }
}
void Background::layout() {
  const float w = surface.width(), h = surface.height();
  root.setSize(w, h); currentGroup->setSize(w, h); oldGroup->setSize(w, h);
  auto fit = [&](ImageNode* node, const std::string& fitMode, TextureHandle handle) {
    node->setPosition(0, 0); node->setSize(w, h);
    node->setFitMode(fitMode == "cover" ? ImageFitMode::Cover : fitMode == "contain" ? ImageFitMode::Contain : ImageFitMode::Stretch);
    if (fitMode == "center" && handle.valid()) {
      const float iw = handle.width / surface.effectiveBufferScale(), ih = handle.height / surface.effectiveBufferScale();
      node->setPosition((w - iw) / 2, (h - ih) / 2); node->setSize(iw, ih);
    }
  };
  fit(image, mode, texture); fit(oldImage, oldMode, oldTexture);
  surface.requestRedraw();
}
}
