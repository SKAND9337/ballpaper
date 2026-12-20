#pragma once
#include "carousel.h"
#include "globe.h"
#include "layout_style.h"
#include <array>
#include <vector>
#include <string_view>
#include <optional>
namespace ballpaper {
struct GalleryPoint { float x,y,w=1; };
struct GalleryCard {
  std::size_t index=0;
  float x=0,y=0,width=0,height=0,rotation=0,yaw=0,depth=0,alpha=1,z=0;
  int shape=0; // Rounded rectangle, slice, hexagon; 5 is a radial sector, 6 a curved globe tile.
  float slope=0,sliceWidth=0;
  float radius=14;
  float radialInner=0,radialOuter=0,radialCenter=0,radialMin=0,radialMax=0,radialGap=0;
  std::optional<std::size_t> secondaryIndex;
  float secondaryMix=0;
  float unfold=0; // Morph the picker mask into a fullscreen rectangle.
  std::optional<GlobePatch> globe;
  GalleryPoint project(float u,float v) const;
  std::optional<std::array<float,2>> hit(float px,float py) const;
};
// Choose a shared tier from physical card coverage, accounting for cover cropping.
int galleryThumbnailSize(float width,float height,float scale,int sourceWidth=0,int sourceHeight=0,int maximum=1024);
float departureExpansion(float progress);
GalleryCard departingCard(const GalleryCard&, GalleryView, bool chosen, float progress, float width, float height);
GalleryCard departingEffectCard(const GalleryCard&, std::string_view effect, GalleryView picker, float progress, float width, float height);
// Interleaved screen x/y/w and original card u/v. Exact endpoints retain the picker mask.
std::vector<float> cardMesh(const GalleryCard&, float padding=0, float pixelScale=1);
int galleryColumns(GalleryView view,float width,const LayoutStyle* style=nullptr,std::size_t count=0);
int galleryCapacity(GalleryView view,float width,float height,const LayoutStyle* style=nullptr,std::size_t count=0);
std::vector<GalleryCard> galleryLayout(GalleryView view,std::size_t count,std::size_t selected,double position,
                                     float width,float height,float angle=0,bool preview=false,const LayoutStyle* style=nullptr,double scrollRow=-1,float displayAspect=0,GlobePan globePan={},float globeZoom=1,float globeFraction=.46F,bool globeMagnify=false);
// The globe leaves room for its filter moons while they are shown.
constexpr float globeFractionAlone=.46F,globeFractionWithMoons=.38F;
// Filter moons orbit the globe on three arcs: 0 top, 1 left, 2 right.
struct MoonArcInput {
  std::vector<std::size_t> ids;
  std::vector<std::size_t> counts;
  float scroll=0;
};
struct Moon {
  std::size_t id=0;
  int arc=0;
  float x=0,y=0,radius=0,alpha=1;
};
struct MoonArcGeometry { float centreX=0,centreY=0,orbit=0,start=0,end=0,length=0,content=0,maxRadius=0; };
MoonArcGeometry moonArc(int arc,float width,float height,float globeRadius);
// The largest moon ring that keeps every moon and the row headers on screen.
float moonRingRadius(float width,float height,float globeRadius);
// Short screens shrink the unzoomed globe a little so its moons and their headers still fit.
float moonGlobeFraction(float width,float height);
// Moons past an arc end taper away instead of clipping, so overflow reads as moons slipping off the orbit.
std::vector<Moon> moonLayout(const std::array<MoonArcInput,3>& arcs,float width,float height,float globeRadius);
float moonScrollLimit(const MoonArcInput& arc,float width,float height,float globeRadius,int index);
std::optional<int> moonArcAt(float x,float y,float width,float height,float globeRadius);
}
