#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ballpaper {
struct GlobeVector { float x=0,y=0,z=0; };
// The library is a wrapping grid seen through a spherical lens, so facing tiles never pinch like poles.
struct GlobePan { float x=0,y=0; };
struct GlobePatch {
  float radius=1,cellAngle=.1F;
  float offsetX=0,offsetY=0; // cell centre relative to the pan, in cells
  float centerX=0,centerY=0,amount=1;
  int slot=0;
  float angularExtent() const {return cellAngle;}
  GlobeVector point(float u,float v) const {
    // Azimuthal equidistant: true shape at the centre, foreshortening only toward the rim.
    const float x=(offsetX+u-.5F)*cellAngle,y=(offsetY+v-.5F)*cellAngle,d=std::hypot(x,y);
    if(d<.000001F)return {x,y,1};
    const float s=std::sin(d)/d;
    return {x*s,y*s,std::cos(d)};
  }
};
struct GlobeGrid {
  static constexpr float pi=3.14159265359F;
  int rows,columns;float cellAngle;
  // Rows span exactly one visible hemisphere, so no cell appears twice on screen.
  explicit GlobeGrid(std::size_t count) {
    rows=std::max(3,int(std::ceil(std::sqrt(count/2.F))));
    columns=std::max(rows,int(std::ceil(float(std::max<std::size_t>(count,1))/rows)));
    cellAngle=pi/rows;
  }
  int slots() const {return rows*columns;}
  int slot(int column,int row) const {return ((row%rows+rows)%rows)*columns+(column%columns+columns)%columns;}
  int slot(std::size_t index) const {return int(index%slots());}
  std::size_t index(int slot,std::size_t count) const {return std::size_t(slot)%count;}
  GlobePan centre(std::size_t index) const {const int s=slot(index);return {float(s%columns),float(s/columns)};}
  GlobePan wrap(GlobePan pan) const {
    return {std::fmod(std::fmod(pan.x,float(columns))+columns,float(columns)),std::fmod(std::fmod(pan.y,float(rows))+rows,float(rows))};
  }
};
}
