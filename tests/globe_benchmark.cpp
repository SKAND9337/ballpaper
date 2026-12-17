#include "gallery_layout.h"
#include <chrono>
#include <iostream>
using namespace ballpaper;
int main() {
  using Clock=std::chrono::steady_clock;
  for(std::size_t count:{500,5000,10000}) {
    GlobeRotation rotation;
    double meshMs=0,turnMs=0;std::size_t vertices=0;int turns=0;
    constexpr int frames=12;
    for(int frame=0;frame<frames;++frame) {
      rotation.turn(.04F,.03F);
      auto start=Clock::now();
      const GlobeGrid grid(count);
      for(int slot=0;slot<grid.slots();++slot) {
        auto patch=grid.patch(slot);patch.rotation=rotation;
        if(auto turn=globeIncomingTurn(patch,.04F,.03F))turns+=*turn;
      }
      turnMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
      start=Clock::now();
      for(const auto& card:galleryLayout(GalleryView::Globe,count,0,0,1920,1080,0,false,nullptr,-1,0,rotation))vertices+=cardMesh(card).size()/5;
      meshMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    }
    std::cout<<count<<" images: mesh="<<meshMs/frames<<" ms, orientation="<<turnMs/frames<<" ms, vertices="<<vertices/frames<<", checksum="<<turns<<'\n';
  }
}
