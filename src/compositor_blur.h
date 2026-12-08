#pragma once
#include "wayland/wayland_connection.h"
#include <functional>
#include <vector>
struct ext_background_effect_manager_v1;
struct ext_background_effect_surface_v1;
struct wl_surface;
namespace ballpaper {
struct BlurBox {
  int x, y, width, height;
  bool operator==(const BlurBox&) const = default;
};
// Optional protocol extension: no compositor-specific runtime or IPC required.
class CompositorBlur final : public WaylandExtension {
public:
  explicit CompositorBlur(WaylandConnection& connection) : connection(connection) {}
  void onGlobal(wl_registry*, std::uint32_t, std::string_view, std::uint32_t) override;
  void onGlobalRemove(std::uint32_t) override;
  void releaseGlobals() override;
  bool supported() const { return manager && blurSupported; }
  void apply(wl_surface*, const std::vector<BlurBox>&);
  void detach();
  std::function<void()> changed;
private:
  WaylandConnection& connection;
  ext_background_effect_manager_v1* manager = nullptr;
  ext_background_effect_surface_v1* effect = nullptr;
  wl_surface* surface = nullptr;
  std::uint32_t global = 0;
  bool blurSupported = false, dirty = true;
  std::vector<BlurBox> previous;
};
}
