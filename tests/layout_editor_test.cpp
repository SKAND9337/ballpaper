#include "layout_editor.h"
#include <cmath>
#include <iostream>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){try{
  LayerConfig config;
  placeLayout(config,0,PlacementTool::Height,.5,.7);
  require(std::abs(config.height-40)<.01,"Height drag did not resize band");
  placeLayout(config,0,PlacementTool::Move,.5,.8);
  auto band=editorBand(config,0);require(std::abs(band.y-.6)<.01 && band.y+band.height<=1.001,"Placement escaped the screen");
  placeLayout(config,0,PlacementTool::Angle,1,.5);require(config.angle==35,"Slice angle not clamped");
  placeLayout(config,7,PlacementTool::Move,.25,.4);
  require(config.layouts[7].fanX==25 && config.layouts[7].fanY==40,"Fan focus drag ignored position");
  auto& fan=config.layouts[7];fan.fanSpread=60;
  for(auto size:{std::array{1920.F,1080.F},std::array{1080.F,1920.F}})
    for(auto corner:{std::array{0.F,0.F},std::array{1.F,0.F},std::array{0.F,1.F},std::array{1.F,1.F}}){
      placeLayout(config,7,PlacementTool::Move,corner[0],corner[1]);
      const float tx=1-corner[0],ty=1-corner[1];
      placeLayout(config,7,PlacementTool::Aim,tx,ty,size[0],size[1]);
      auto cards=galleryLayout(GalleryView::Fan,24,12,12,size[0],size[1],0,false,&fan);
      bool target=false;for(const auto& card:cards)if(card.hit(size[0]*(corner[0]+tx)/2,size[1]*(corner[1]+ty)/2))target=true;
      require(target,"Corner fan does not cover its aim ray at this display aspect ratio");
      require(fan.fanX==corner[0]*100 && fan.fanY==corner[1]*100 && fan.fanSpread==60,"Aiming changed the origin or spread");
      const auto rotation=fan.fanRotation;
      placeLayout(config,7,PlacementTool::Aim,corner[0],corner[1],size[0],size[1]);
      require(fan.fanRotation==rotation,"Clicking the origin changed direction");
    }
  fan.height=40;fan.position=100;fan.fanX=fan.fanY=0;
  placeLayout(config,7,PlacementTool::Aim,.5,.6,1920,1080);
  require(std::abs(fanDirectionDegrees(fan)-90)<.001,"Aiming ignored the band's position");
  fan.height=100;fan.position=50;
  const auto lockedRatio=config.layouts[1].cardHeight/config.layouts[1].cardWidth;
  placeLayout(config,1,PlacementTool::Cards,.8,.85);
  require(std::abs(config.layouts[1].cardHeight/config.layouts[1].cardWidth-lockedRatio)<.001,"Locked card sizing changed proportions");
  config.layouts[1].independentCardSize=true;
  placeLayout(config,1,PlacementTool::Cards,.8,.85);
  require(std::abs(config.layouts[1].cardWidth-60)<.01 && std::abs(config.layouts[1].cardHeight-70)<.01,"Card sizing used wrong space");
  require(config.layouts[2].height==100 && config.layouts[2].position==50,"Editing changed another profile");
  for(int i=0;i<int(galleryIds.size());++i)for(auto tool:{PlacementTool::Move,PlacementTool::Aim,PlacementTool::Height,PlacementTool::Cards,PlacementTool::Angle,PlacementTool::Ring}){
    for(auto point:{-1.F,0.F,.5F,1.F,2.F}){placeLayout(config,i,tool,point,point);validateLayerConfig(config);}
  }
  std::cout<<"Visual placement boundaries and independent profiles passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
