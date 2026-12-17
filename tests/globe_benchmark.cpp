#include "gallery_layout.h"
#include <chrono>
#include <iostream>
using namespace ballpaper;
int main() {
  using Clock=std::chrono::steady_clock;
  for(std::size_t count:{500,5000,10000}) {
    GlobePan pan;
    double layoutMs=0,meshMs=0;std::size_t vertices=0,cards=0;
    constexpr int frames=12;
    for(int frame=0;frame<frames;++frame) {
      pan={pan.x+.4F,pan.y+.3F};
      auto start=Clock::now();
      const auto layout=galleryLayout(GalleryView::Globe,count,0,0,1920,1080,0,false,nullptr,-1,0,pan);
      layoutMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
      start=Clock::now();
      for(const auto& card:layout)vertices+=cardMesh(card).size()/5;
      meshMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
      cards+=layout.size();
    }
    std::cout<<count<<" images: layout="<<layoutMs/frames<<" ms, mesh="<<meshMs/frames<<" ms, tiles="<<cards/frames<<", vertices="<<vertices/frames<<'\n';
  }
}
