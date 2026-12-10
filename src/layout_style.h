#pragma once
#include <array>
#include <cmath>
#include <string>
#include <string_view>
namespace ballpaper {
enum class GalleryView { Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan };
inline constexpr std::array<std::string_view,8> galleryNames{"Slices","Depth","Wall","Hex","Sandy","Hand","Collection","Fan"};
inline constexpr std::array<std::string_view,8> galleryIds{"slices","depth","wall","hex","sandy","hand","collection","fan"};
inline constexpr std::array<std::string_view,9> departureEffects{"default","unfold","lift","drop","spin","scatter","fold","slide","peel"};
inline constexpr std::array<std::string_view,9> departureLabels{"Picker default","Unfold","Lift","Tile drop","Spin","Scatter","Fold away","Slide apart","Peel away"};
inline GalleryView departureMotion(std::string_view effect,GalleryView picker) {
  for(std::size_t i=1;i<departureEffects.size();++i)if(effect==departureEffects[i])return static_cast<GalleryView>(i-1);
  return picker;
}
struct LayoutStyle {
  float height=100, position=50, cardWidth=32, cardHeight=66, gap=28, angle=10;
  float radius=16, borderWidth=0, falloff=280, ringWidth=66, ringHeight=40;
  float fanX=50, fanY=100, fanSpread=360, fanGap=0, fanOpening=0, fanRotation=0;
  int fanCount=12;
  int columns=6, rows=3;
  std::string borderColor="#ffffff", edge="bottom";
  std::string borderThemeRole;
  std::string departureEffect="default";
  int departureDuration=2200,fullscreenHold=300;
  bool independentCardSize=false;
  bool separatePreview=false;
  float previewWidth=52, previewHeight=88;
  std::string previewAspect="free";
};
inline bool hasPreviewCard(GalleryView view) {
  return view==GalleryView::Depth || view==GalleryView::Sandy || view==GalleryView::Hand || view==GalleryView::Collection;
}
inline float fanBaseDegrees(const LayoutStyle& style) {
  return style.edge=="top"?180:style.edge=="left"?90:style.edge=="right"?270:0;
}
inline float fanDirectionDegrees(const LayoutStyle& style) {
  return std::fmod(fanBaseDegrees(style)+style.fanRotation,360.F);
}
inline LayoutStyle defaultLayoutStyle(GalleryView view) {
  LayoutStyle s;
  switch(view) {
    case GalleryView::Depth:s.cardWidth=52;s.cardHeight=88;s.gap=60;s.angle=28;s.radius=24;break;
    case GalleryView::Wall:s.gap=12;s.radius=12;break;
    case GalleryView::Hex:s.gap=8;s.radius=0;s.departureDuration=2600;break;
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
