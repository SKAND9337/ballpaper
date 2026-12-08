#pragma once
#include "runtime.h"
#include "render/scene/image_node.h"
#include "render/scene/rect_node.h"
#include "wayland/surface.h"
#include <optional>

struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;
namespace papers {
class BackgroundShell final : public WaylandExtension {
public:
  explicit BackgroundShell(WaylandConnection&) {}
  void onGlobal(wl_registry*, std::uint32_t, std::string_view, std::uint32_t) override;
  void releaseGlobals() override;
  zwlr_layer_shell_v1* manager = nullptr;
};
class BackgroundSurface final : public Surface {
public:
  BackgroundSurface(WaylandConnection& connection, wl_output* output, bool interactive = false);
  ~BackgroundSurface() override;
  bool initialize() override;
private:
  wl_output* output;
  bool interactive;
  zwlr_layer_surface_v1* layer = nullptr;
};
class Background {
public:
  Background(Runtime& runtime, wl_output* output);
  ~Background();
  void apply(const std::string& path, const std::string& mode, std::function<void(bool)> completion);
  void cancelPending();
  bool running() const { return surface.isRunning(); }
private:
  void layout();
  Runtime& runtime;
  RectNode root;
  ImageNode* image = nullptr;
  ImageNode* oldImage = nullptr;
  RectNode* currentGroup = nullptr;
  RectNode* oldGroup = nullptr;
  BackgroundSurface surface;
  std::optional<ImageDecodeRequest> active, pending, previous;
  AsyncTextureCache::ReadySubscription subscription;
  TextureHandle texture;
  TextureHandle oldTexture;
  float fade = 1;
  std::string oldMode;
  std::string mode = "cover";
};
}
