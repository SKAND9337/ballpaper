#pragma once
#include "render/scene/custom_draw_node.h"
namespace ballpaper {
// Samples the application's framebuffer; desktop pixels remain compositor-owned.
class GlassNode final : public CustomDrawNode {
public:
  bool glass = true, selected = false, hovered = false, pressed = false, destructive = false;
  bool tintFallback = false;
  float frosting = 50;
  void draw(RenderBackend&, const CustomDrawContext&) const override;
};
struct GlassControl {
  GlassNode* body;
  bool selected = false, hovered = false, pressed = false, destructive = false;
};
inline void styleGlass(GlassControl& c, bool glass, float frosting, bool tintFallback=false) {
  c.body->glass = glass; c.body->frosting = frosting;
  c.body->tintFallback = tintFallback;
  c.body->selected = c.selected; c.body->hovered = c.hovered;
  c.body->pressed = c.pressed; c.body->destructive = c.destructive; c.body->markPaintDirty();
}
}
