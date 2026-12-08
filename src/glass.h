#pragma once
// Adapted from NoTaker src/app/controls.hpp, Copyright (c) 2026 barrulus, MIT.
// The upstream notice is retained in data/notaker-LICENSE.
#include "render/scene/rect_node.h"
namespace papers {
struct GlassControl {
  RectNode *body, *reflection, *shadow;
  bool selected = false, hovered = false, pressed = false, destructive = false;
};
inline Color mixColor(Color a, Color b, float t) {
  return {a.r + (b.r-a.r)*t, a.g + (b.g-a.g)*t, a.b + (b.b-a.b)*t, a.a + (b.a-a.a)*t};
}
inline void styleGlass(GlassControl& control, bool glass) {
  const auto background = rgbHex(0x15191f), raised = rgbHex(0x252a30);
  const auto tint = rgbHex(control.destructive ? 0xe49691 : 0xeac59b);
  const auto white = rgbHex(0xffffff);
  if (!glass) {
    control.body->setStyle({.fill = control.selected ? tint : control.hovered ? rgbHex(0x353c45) : raised, .radius = 10});
    control.reflection->setVisible(false); control.shadow->setVisible(false); return;
  }
  auto base = mixColor(raised, tint, control.selected ? .30F : control.hovered ? .20F : .09F);
  if (control.pressed) base = mixColor(base, background, .25F);
  const auto top = mixColor(base, white, control.hovered ? .16F : .10F);
  const auto bottom = mixColor(base, background, .24F);
  const auto rim = mixColor(base, tint, control.selected ? .70F : control.hovered ? .55F : .24F);
  control.body->setStyle({.border = rim, .fillMode = FillMode::LinearGradient,
    .gradientDirection = GradientDirection::Vertical,
    .gradientStops = {{{0, top}, {.48F, mixColor(top, bottom, .48F)}, {.75F, mixColor(top, bottom, .75F)}, {1, bottom}}},
    .radius = 9, .borderWidth = 1});
  control.reflection->setVisible(true);
  control.reflection->setStyle({.fillMode = FillMode::LinearGradient, .gradientDirection = GradientDirection::Vertical,
    .gradientStops = {{{0, rgba(1,1,1,control.pressed ? .04F : .12F)}, {.5F, rgba(1,1,1,.04F)}, {.8F, rgba(1,1,1,.01F)}, {1, rgba(1,1,1,0)}}},
    .radius = {8,8,3,3}});
  control.shadow->setVisible(true);
  control.shadow->setStyle({.fill = rgba(0,0,0,.25F), .radius = 9, .softness = 2, .outerShadow = true});
}
}
