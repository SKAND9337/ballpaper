#pragma once
#include "desktop_capture.h"
#include "render/scene/custom_draw_node.h"
namespace ballpaper {
class DesktopFrostNode final : public CustomDrawNode {
public:
  std::shared_ptr<const DesktopSnapshot> snapshot;
  void draw(RenderBackend&,const CustomDrawContext&) const override;
};
}
