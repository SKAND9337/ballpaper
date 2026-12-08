#pragma once
#include <array>
#include <string>
#include <string_view>
namespace ballpaper {
enum class GalleryView { Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan };
inline constexpr std::array<std::string_view,8> galleryNames{"Slices","Depth","Wall","Hex","Sandy","Hand","Collection","Fan"};
inline constexpr std::array<std::string_view,8> galleryIds{"slices","depth","wall","hex","sandy","hand","collection","fan"};
struct LayoutStyle {
  float height=100, position=50, cardWidth=32, cardHeight=66, gap=28, angle=10;
  float radius=16, borderWidth=0, falloff=280, ringWidth=66, ringHeight=40;
  float fanX=50, fanY=100, fanSpread=360, fanGap=0, fanOpening=0;
  int fanCount=12;
  int columns=6, rows=3;
  std::string borderColor="#ffffff", edge="bottom", transition="global", transitionDirection="left";
  int transitionDuration=300;
};
inline LayoutStyle defaultLayoutStyle(GalleryView view) {
  LayoutStyle s;
  switch(view) {
    case GalleryView::Depth:s.cardWidth=52;s.cardHeight=88;s.gap=60;s.angle=28;s.radius=24;break;
    case GalleryView::Wall:s.gap=12;s.radius=12;break;
    case GalleryView::Hex:s.gap=8;s.radius=0;break;
    case GalleryView::Sandy:s.cardWidth=32;s.cardHeight=55;s.angle=9;s.radius=20;break;
    case GalleryView::Hand:s.cardWidth=28;s.cardHeight=65;s.gap=16;s.angle=70;s.radius=20;break;
    case GalleryView::Fan:s.radius=0;break;
    default:break;
  }
  return s;
}
inline std::array<LayoutStyle,galleryIds.size()> defaultLayoutStyles() {
  std::array<LayoutStyle,galleryIds.size()> result;
  for(int i=0;i<static_cast<int>(galleryIds.size());++i)result[i]=defaultLayoutStyle(static_cast<GalleryView>(i));
  return result;
}
}
