#pragma once
#include "wayland/wayland_connection.h"
#include <functional>
#include <memory>
#include <vector>

struct zwlr_screencopy_manager_v1;
namespace ballpaper {
// One output, in its untransformed buffer orientation. Never written to disk.
struct DesktopSnapshot {
  int width=0, height=0, transform=0;
  bool bgra=true, yInvert=false;
  std::vector<unsigned char> pixels;
};
class DesktopCapture final : public WaylandExtension {
public:
  explicit DesktopCapture(WaylandConnection& connection);
  ~DesktopCapture() override;
  void onGlobal(wl_registry*,std::uint32_t,std::string_view,std::uint32_t) override;
  void onGlobalRemove(std::uint32_t) override;
  void releaseGlobals() override;
  // Empty output captures candidates before mapping; the layer's output-enter
  // event then selects the correct one without changing compositor placement.
  void start(const std::string& output);
  bool pending() const;
  void cancel();
  std::shared_ptr<const DesktopSnapshot> take(const std::string& output);
  std::function<void()> changed;
private:
  struct Frame;
  WaylandConnection& connection;
  zwlr_screencopy_manager_v1* manager=nullptr;
  std::uint32_t global=0;
  std::size_t allocated=0;
  std::vector<std::unique_ptr<Frame>> frames;
};
}
