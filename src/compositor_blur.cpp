#include "compositor_blur.h"
#include "ext-background-effect-client.h"
#include <wayland-client.h>
namespace ballpaper {
void CompositorBlur::onGlobal(wl_registry* registry, std::uint32_t name, std::string_view interface, std::uint32_t) {
  if (interface != ext_background_effect_manager_v1_interface.name || manager) return;
  global = name;
  manager = static_cast<ext_background_effect_manager_v1*>(wl_registry_bind(registry, name, &ext_background_effect_manager_v1_interface, 1));
  static const ext_background_effect_manager_v1_listener listener{
    .capabilities = [](void* data, ext_background_effect_manager_v1*, std::uint32_t flags) {
      auto& self = *static_cast<CompositorBlur*>(data);
      self.blurSupported = (flags & EXT_BACKGROUND_EFFECT_MANAGER_V1_CAPABILITY_BLUR) != 0;
      self.dirty = true;
      if (self.changed) self.changed();
    }
  };
  ext_background_effect_manager_v1_add_listener(manager, &listener, this);
}
void CompositorBlur::onGlobalRemove(std::uint32_t name) {
  if (name != global) return;
  detach();
  if (manager) ext_background_effect_manager_v1_destroy(manager);
  manager = nullptr; global = 0; blurSupported = false;
  if (changed) changed();
}
void CompositorBlur::detach() {
  if (effect) ext_background_effect_surface_v1_destroy(effect);
  effect = nullptr; surface = nullptr; previous.clear(); dirty = true;
}
void CompositorBlur::releaseGlobals() {
  changed = {}; detach();
  if (manager) ext_background_effect_manager_v1_destroy(manager);
  manager = nullptr; global = 0; blurSupported = false;
}
void CompositorBlur::apply(wl_surface* target, const std::vector<BlurBox>& boxes) {
  if (!manager || !target) return;
  if (surface != target) { detach(); surface = target; }
  if (!effect) {
    effect = ext_background_effect_manager_v1_get_background_effect(manager, surface);
    dirty = true;
  }
  const std::vector<BlurBox> empty;
  const auto& requested = blurSupported ? boxes : empty;
  if (!dirty && previous == requested) return;
  wl_region* region = nullptr;
  if (!requested.empty()) {
    region = wl_compositor_create_region(connection.compositor());
    for (const auto& b : requested) wl_region_add(region, b.x, b.y, b.width, b.height);
  }
  ext_background_effect_surface_v1_set_blur_region(effect, region);
  if (region) wl_region_destroy(region);
  previous = requested; dirty = false;
  // Double-buffered with the frame prepared by Picker; never commit a partial layout here.
}
}
