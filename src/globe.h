#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace ballpaper {
struct GlobeVector { float x=0,y=0,z=0; };
// Unit quaternion: rotations are applied in screen space, including across poles.
struct GlobeRotation {
  float w=1,x=0,y=0,z=0;
  GlobeVector apply(GlobeVector p) const {
    const GlobeVector t{2*(y*p.z-z*p.y),2*(z*p.x-x*p.z),2*(x*p.y-y*p.x)};
    return {p.x+w*t.x+y*t.z-z*t.y,p.y+w*t.y+z*t.x-x*t.z,p.z+w*t.z+x*t.y-y*t.x};
  }
  GlobeVector inverse(GlobeVector p) const {return GlobeRotation{w,-x,-y,-z}.apply(p);}
  void turn(float horizontal,float vertical) {
    const float angle=std::hypot(horizontal,vertical);
    if(angle<.000001F)return;
    const float s=std::sin(angle/2)/angle;
    const float a=std::cos(angle/2),b=-vertical*s,c=horizontal*s;
    *this={a*w-b*x-c*y,a*x+b*w+c*z,a*y-b*z+c*w,a*z+b*y-c*x};
    const float norm=std::sqrt(w*w+x*x+y*y+z*z);
    w/=norm;x/=norm;y/=norm;z/=norm;
  }
};
struct GlobePatch {
  GlobeRotation rotation;
  float radius=1,longitude=0,latitude=0,longitudeSpan=0,latitudeSpan=0;
  float centerX=0,centerY=0,amount=1;
  int slot=0,imageTurn=0;
  int pole=0; // -1 north, +1 south; one continuous image per circular cap.
  static std::array<float,2> disk(float u,float v) {
    const float a=2*u-1,b=2*v-1;
    return {a*std::sqrt(std::max(0.F,1-b*b/2)),b*std::sqrt(std::max(0.F,1-a*a/2))};
  }
  static std::array<float,2> square(float x,float y) {
    const float a=2+x*x-y*y,b=2-x*x+y*y,k=2*std::sqrt(2.F);
    const auto root=[](float v){return std::sqrt(std::max(0.F,v));};
    return {.5F+.25F*(root(a+k*x)-root(a-k*x)),.5F+.25F*(root(b+k*y)-root(b-k*y))};
  }
  std::array<float,2> textureUV(float u,float v) const {
    if(pole) {
      const auto d=disk(u,v);u=std::lerp(u,.5F+d[0]/2,amount);v=std::lerp(v,.5F+d[1]/2,amount);
    }
    return {u,v};
  }
  float imageAngle() const {
    // Unwind the image smoothly as the chosen tile expands to the desktop.
    return (imageTurn==3?-1:imageTurn)*1.57079632679F*amount;
  }
  float angularExtent() const {return pole?latitudeSpan:(longitudeSpan+latitudeSpan)/2;}
  GlobeVector imageDown(int turn) const {
    const auto a=point(.4F,.5F),b=point(.6F,.5F),c=point(.5F,.4F),d=point(.5F,.6F);
    switch(turn) {
      case 1:return {a.x-b.x,a.y-b.y,0};
      case 2:return {c.x-d.x,c.y-d.y,0};
      case 3:return {b.x-a.x,b.y-a.y,0};
      default:return {d.x-c.x,d.y-c.y,0};
    }
  }
  int uprightTurn() const {
    int best=0;float score=-2;
    for(int turn=0;turn<4;++turn) {
      const auto down=imageDown(turn);const float length=std::hypot(down.x,down.y);
      const float value=length>.00001F?down.y/length:-2;
      if(value>score){score=value;best=turn;}
    }
    return best;
  }
  GlobeVector point(float u,float v) const {
    if(pole) {
      const auto d=disk(u,v);const float r=std::sin(latitudeSpan);
      const float x=d[0]*r,z=-pole*d[1]*r;
      return rotation.apply({x,pole*std::sqrt(std::max(0.F,1-x*x-z*z)),z});
    }
    const float lon=longitude+(u-.5F)*longitudeSpan,lat=latitude+(v-.5F)*latitudeSpan;
    return rotation.apply({std::sin(lon)*std::cos(lat),std::sin(lat),std::cos(lon)*std::cos(lat)});
  }
};
// Reorient only fully hidden tiles. Look ahead along the current rolling axis
// to estimate their readable orientation on arrival, rather than using the
// mirrored tangent plane on the back of the sphere.
inline std::optional<int> globeIncomingTurn(GlobePatch patch,float horizontal,float vertical) {
  constexpr float pi=3.14159265359F;
  if(patch.point(.5F,.5F).z>=-std::sin(std::min(pi/2,patch.angularExtent()))-.01F)return {};
  const float angle=std::hypot(horizontal,vertical);if(angle<.000001F)return {};
  const float dx=horizontal/angle*.12F,dy=vertical/angle*.12F;
  float bestDepth=0;std::optional<GlobePatch> arrival;
  for(int step=0;step<53;++step) {
    patch.rotation.turn(dx,dy);
    const float depth=patch.point(.5F,.5F).z;
    if(depth>bestDepth){bestDepth=depth;arrival=patch;}
    if(depth>.8F)break;
  }
  // Only the best arrival contributes; do not recompute image tangents at
  // every intermediate step for every hidden tile on each pointer event.
  return arrival?std::optional<int>{arrival->uprightTurn()}:std::nullopt;
}
// The outer latitude bands are single caps. Grow the remaining bands so every
// wallpaper still has a slot, including the images formerly in the pole wedges.
struct GlobeGrid {
  static constexpr float pi=3.14159265359F;
  int rows,columns;
  explicit GlobeGrid(std::size_t count) {
    rows=std::max(5,int(std::ceil(std::sqrt(count/2.F))));if(rows%2==0)++rows;
    columns=std::max(10,int(std::ceil(std::max(0.F,float(count)-2)/(rows-2))));
  }
  int bodySlots() const {return (rows-2)*columns;}
  int slots() const {return bodySlots()+2;}
  int equator() const {return (rows-2)/2*columns;}
  std::size_t index(int slot,std::size_t count) const {return (slot-equator()+slots())%slots()%count;}
  int slot(std::size_t index) const {return (index+equator())%slots();}
  GlobePatch patch(int slot) const {
    GlobePatch p;p.slot=slot;
    if(slot>=bodySlots()) {
      p.pole=slot==bodySlots()?-1:1;p.latitude=p.pole*pi/2;p.latitudeSpan=pi/rows;
    } else {
      p.longitude=(slot%columns)*2*pi/columns;p.latitude=-pi/2+(slot/columns+1.5F)*pi/rows;
      p.longitudeSpan=2*pi/columns;p.latitudeSpan=pi/rows;
    }
    return p;
  }
};
}
