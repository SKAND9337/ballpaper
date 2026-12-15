#pragma once
#include <algorithm>
#include <array>
#include <cmath>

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
  GlobeVector point(float u,float v) const {
    const float lon=longitude+(u-.5F)*longitudeSpan,lat=latitude+(v-.5F)*latitudeSpan;
    return rotation.apply({std::sin(lon)*std::cos(lat),std::sin(lat),std::cos(lon)*std::cos(lat)});
  }
};
}
