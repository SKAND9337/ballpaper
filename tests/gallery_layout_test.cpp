#include "gallery_layout.h"
#include "scroll_input.h"
#include <cmath>
#include <set>
#include <stdexcept>
#include <iostream>
using namespace ballpaper;
void require(bool value,const char* error){if(!value)throw std::runtime_error(error);}
int main(){
  try {
    for(auto view:{GalleryView::Depth,GalleryView::Sandy,GalleryView::Hand,GalleryView::Collection})
      for(auto edge:{"bottom","left","top","right"})for(auto size:{std::array{1920.F,1080.F},std::array{1080.F,1920.F}}) {
        auto style=defaultLayoutStyle(view);style.edge=edge;style.height=60;
        const auto before=galleryLayout(view,24,12,12,size[0],size[1]*.6F,0,false,&style);
        style.separatePreview=true;style.previewWidth=70;style.previewHeight=80;
        for(auto aspect:{"free","16:9","16:10","21:9","4:3","3:2","1:1","9:16","display"}) {
          style.previewAspect=aspect;
          const auto cards=galleryLayout(view,24,12,12,size[0],size[1]*.6F,0,false,&style);
          for(const auto& c:cards) {
            if(c.index!=12) {
              for(const auto& old:before)if(old.index==c.index)
                require(c.width==old.width && c.height==old.height && std::abs(c.x-old.x)<.001F && std::abs(c.y-old.y)<.001F,"Preview sizing changed a neighbouring card");
              continue;
            }
            const bool side=view==GalleryView::Hand && (style.edge=="left" || style.edge=="right");
            if(style.previewAspect!="free") {
              const float ratio=side?c.height/c.width:c.width/c.height;
              const auto colon=style.previewAspect.find(':');
              const float expected=colon==std::string::npos?size[0]/size[1]:std::stof(style.previewAspect.substr(0,colon))/std::stof(style.previewAspect.substr(colon+1));
              require(std::abs(ratio-expected)<.001F,"Selected card ignored its locked aspect or band height");
            }
            auto inside=c.project(.5F,.5F);require(c.hit(inside.x,inside.y).has_value(),"Resized preview is not selectable");
            const auto depart=departingCard(c,view,true,0,size[0],size[1]);
            require(depart.width==c.width && depart.height==c.height,"Departure jumped from the resized preview");
          }
          const auto moving=galleryLayout(view,24,13,12.00001,size[0],size[1]*.6F,0,false,&style);
          for(const auto& c:cards)for(const auto& next:moving)if(c.index==next.index)
            require(std::abs(c.width-next.width)<.1F && std::abs(c.height-next.height)<.1F,"Preview dimensions jump when selection changes");
          const auto single=galleryLayout(view,1,0,0,size[0],size[1]*.6F,0,false,&style);
          require(single.size()==1 && single[0].width>0 && single[0].height>0,"Single-item preview invalid");
        }
      }
    for(auto view:{GalleryView::Slices,GalleryView::Depth,GalleryView::Hex,GalleryView::Fan}) {
      auto cards=galleryLayout(view,12,0,0,1440,1000,14);
      const auto source=cards.back();
      for(const auto effect:departureEffects) {
        const auto motion=departureMotion(effect,view);
        if(effect=="default")require(motion==view,"Picker default ignores layout");
        const auto start=departingCard(source,motion,true,0,1440,1000);
        require(start.x==source.x && start.y==source.y && std::abs(start.width-source.width)<.01F && start.shape==source.shape,"Departure changed its starting card");
        const auto end=departingCard(source,motion,true,1,1440,1000);
        require(end.index==source.index && end.width==1440 && end.height==1000 && end.x==720 && end.y==500
          && end.unfold==1 && end.yaw==0 && end.depth==0 && std::abs(std::sin(end.rotation))<.00001F,"Departure does not end at the wallpaper plane");
        require(departingCard(source,motion,false,1,1440,1000).alpha==0,"Departure retained neighbours");
        for(float t:{.1F,.5F,.9F}) {
          const auto card=departingCard(source,motion,true,t,1440,1000);
          for(float u:{0.F,.5F,1.F}){auto point=card.project(u,.5F);require(std::isfinite(point.x) && point.w>0,"Departure crossed the camera plane");}
        }
      }
    }
    // Globe: geometry and picking agree after unrestricted rotations, including poles.
    GlobeRotation orientation;
    for(int step=0;step<32;++step) {
      orientation.turn(.37F,.29F);
      for(std::size_t count:{1,2,24,73,500}) {
        const auto globe=galleryLayout(GalleryView::Globe,count,0,0,1280,720,0,false,nullptr,-1,0,orientation);
        require(!globe.empty(),"Globe disappeared across a pole");
        for(float y=-.85F;y<.9F;y+=.17F)for(float x=-.85F;x<.9F;x+=.19F) {
          if(x*x+y*y>.94F)continue;
          bool found=false;
          for(const auto& c:globe)if(c.hit(640+x*331.2F,360+y*331.2F))found=true;
          require(found,"Globe has an unselectable hole or longitude seam");
        }
        for(const auto& c:globe) {
          require(c.index<count && c.globe.has_value(),"Invalid globe wallpaper identity");
          const auto p=c.project(.43F,.57F);
          if(c.globe->point(.43F,.57F).z>.05F) {
            const auto hit=c.hit(p.x,p.y);
            require(hit && std::abs((*hit)[0]-.43F)<.001F && std::abs((*hit)[1]-.57F)<.001F,"Globe hit test disagrees with its curved mesh");
          }
          require(!c.hit(0,0),"Globe selected outside its silhouette");
        }
      }
    }
    for(std::size_t count:{1,2,24,50,73,500}) {
      const GlobeGrid grid(count);std::set<std::size_t> identities;int caps=0;
      for(int slot=0;slot<grid.slots();++slot) {
        auto patch=grid.patch(slot);identities.insert(grid.index(slot,count));
        require(grid.index(grid.slot(grid.index(slot,count)),count)==grid.index(slot,count),"Globe selection lost its wallpaper slot");
        if(!patch.pole)continue;
        ++caps;GlobeRotation facing;facing.turn(0,-patch.latitude);
        const auto cards=galleryLayout(GalleryView::Globe,count,0,0,1280,720,0,false,nullptr,-1,0,facing);
        const auto cap=std::find_if(cards.begin(),cards.end(),[&](const auto& c){return c.globe->pole==patch.pole;});
        require(cap!=cards.end(),"Pole cap disappeared when facing camera");
        const float r=331.2F*std::sin(patch.latitudeSpan);
        for(float y=-.8F;y<=.8F;y+=.2F)for(float x=-.8F;x<=.8F;x+=.2F) {
          if(x*x+y*y>.8F)continue;
          const auto hit=cap->hit(640+x*r,360+y*r);
          require(hit.has_value(),"Pole still has a gap between wedges");
          const auto texture=cap->globe->textureUV((*hit)[0],(*hit)[1]);
          require(std::abs(texture[0]-(.5F+x/2))<.001F && std::abs(texture[1]-(.5F+y/2))<.001F,"Pole image pinches at the centre");
        }
        for(int turn=0;turn<4;++turn) {
          auto source=*cap;source.globe->imageTurn=turn;
          const auto end=departingCard(source,GalleryView::Globe,true,1,1280,720);
          const auto corner=end.project(0,0),opposite=end.project(1,1);const auto uv=end.globe->textureUV(0,0);
          require(std::abs(corner.x)<.01F && std::abs(corner.y)<.01F && std::abs(opposite.x-1280)<.01F && std::abs(opposite.y-720)<.01F && std::abs(uv[0])+std::abs(uv[1])<.001F,"Pole selection does not expand to an upright complete wallpaper");
        }
      }
      require(caps==2 && identities.size()==count,"Single-image caps dropped library wallpapers");
    }
    // Arrival orientation is adjusted on the hidden hemisphere, never on-screen.
    for(auto motion:{std::array{0.F,.06F},std::array{0.F,-.06F},std::array{.04F,.05F}}) {
      const GlobeGrid grid(50);std::vector<int> turns(grid.slots());GlobeRotation rolling;
      int changed=0,upright=0;
      for(int step=0;step<210;++step) {
        rolling.turn(motion[0],motion[1]);
        for(int slot=0;slot<grid.slots();++slot) {
          auto patch=grid.patch(slot);patch.rotation=rolling;
          const auto next=globeIncomingTurn(patch,motion[0],motion[1]);
          if(patch.point(.5F,.5F).z>=0)require(!next,"Visible wallpaper changed orientation");
          if(next && *next!=turns[slot]){turns[slot]=*next;++changed;}
          if(step>100 && patch.point(.5F,.5F).z>.98F) {
            const auto down=patch.imageDown(turns[slot]);
            require(down.y>0,"Wallpaper returned upside down after rolling");++upright;
          }
        }
      }
      require(changed>0 && upright>0,"Blind-side orientation never updated");
    }
    const auto original=orientation.apply({.2F,.3F,.4F});
    for(int i=0;i<10000;++i)orientation.turn(.013F,-.017F);
    for(int i=0;i<10000;++i)orientation.turn(-.013F,.017F);
    const auto restored=orientation.apply({.2F,.3F,.4F});
    require(std::abs(original.x-restored.x)+std::abs(original.y-restored.y)+std::abs(original.z-restored.z)<.001F,"Globe rotation drifts or locks at poles");
    const auto globe=galleryLayout(GalleryView::Globe,73,0,0,1280,720);
    for(const auto& c:globe) {
      const auto mesh=cardMesh(c);
      for(std::size_t i=0;i<mesh.size();i+=5) {
        require(std::isfinite(mesh[i]) && std::isfinite(mesh[i+1]),"Globe mesh has invalid vertices");
        require(std::hypot(mesh[i]-640,mesh[i+1]-360)<331.3F,"Globe mesh escaped its silhouette");
      }
    }
    const auto source=globe.back();
    // Dense libraries must not rebuild the small-library triangle count for
    // every thumbnail. Verify the reduced mesh still follows the sphere at
    // physical-pixel scale, including rotated limb tiles and HiDPI output.
    for(std::size_t count:{5000,10000})for(float scale:{1.F,2.F}) {
      const auto dense=galleryLayout(GalleryView::Globe,count,0,0,1920,1080,0,false,nullptr,-1,0,orientation);
      std::size_t vertices=0;
      for(const auto& card:dense) {
        const auto mesh=cardMesh(card,0,scale);vertices+=mesh.size()/5;
        if(card.globe->point(.5F,.5F).z>.1F)require(!mesh.empty(),"Dense globe lost a visible tile");
        for(std::size_t i=0;i<mesh.size();i+=5) {
          require(std::isfinite(mesh[i]) && std::isfinite(mesh[i+1]),"Dense globe has invalid vertices");
          require(std::hypot(mesh[i]-960,mesh[i+1]-540)<496.9F,"Dense globe escaped its silhouette");
        }
        if(card.globe->pole)continue;
        for(std::size_t i=0;i<mesh.size();i+=15) {
          const float u=(mesh[i+3]+mesh[i+8]+mesh[i+13])/3,v=(mesh[i+4]+mesh[i+9]+mesh[i+14])/3;
          const auto exact=card.project(u,v);
          const float x=(mesh[i]+mesh[i+5]+mesh[i+10])/3,y=(mesh[i+1]+mesh[i+6]+mesh[i+11])/3;
          require(std::hypot(exact.x-x,exact.y-y)*scale<.6F,"Dense globe mesh is visibly faceted");
        }
      }
      require(vertices<count*40,"Dense globe tessellation no longer scales with tile size");
    }
    const auto end=departingCard(source,GalleryView::Globe,true,1,1280,720);
    const auto corner=end.project(0,0),opposite=end.project(1,1);
    require(std::abs(corner.x)<.01F && std::abs(corner.y)<.01F && std::abs(opposite.x-1280)<.01F && std::abs(opposite.y-720)<.01F,"Globe selection does not unfold to the screen");
    ScrollInput wheel;
    require(wheel.take(.25,0,10)==0 && wheel.take(.25,0,20)==0 && wheel.take(.5,0,30)==1,"Fractional wheel input lost");
    require(wheel.take(.75,0,40)==0 && wheel.take(-1,0,50)==-1,"Wheel reversal retained old residue");
    require(wheel.take(40,0,60)==3 && wheel.take(.2,1,70)==0,"Wheel burst queued movement into another gesture");
    for(auto view:{GalleryView::Slices,GalleryView::Depth,GalleryView::Wall,GalleryView::Hex,GalleryView::Sandy,GalleryView::Hand,GalleryView::Collection})
      for(auto size:{std::array{672.F,230.F},std::array{1392.F,690.F},std::array{2512.F,1130.F}})
        for(std::size_t count:{0,1,2,5,9,18,1000}) for(double position:{-1.2,0.,.3,4.7,998.9}) {
          std::size_t selected=count?static_cast<std::size_t>(std::llround(std::abs(position)))%count:0;
          auto cards=galleryLayout(view,count,selected,position,size[0],size[1],18);
          require(count==0?cards.empty():!cards.empty(),"Empty/single library layout failed");
          std::set<std::size_t> ids;
          for(const auto& c:cards){
            require(c.index<count && ids.insert(c.index).second,"Repeated or invalid wallpaper identity");
            require(c.width>0 && c.height>0,"Non-positive card extent");
            for(auto uv:{std::array{.5F,.5F},std::array{.4F,.4F},std::array{.6F,.6F}}){
              auto point=c.project(uv[0],uv[1]);auto hit=c.hit(point.x,point.y);
              require(std::isfinite(point.x) && point.w>.1F,"Invalid perspective");
              require(hit && std::abs((*hit)[0]-uv[0])<.001F && std::abs((*hit)[1]-uv[1])<.001F,"Perspective hit test differs from rendering");
            }
            auto outside=c.project(-.2F,.5F);require(!c.hit(outside.x,outside.y),"Outside card activated");
            if(c.shape==2){auto corner=c.project(.01F,.01F);require(!c.hit(corner.x,corner.y),"Transparent hex corner activated");}
          }
        }
    // A spread card must settle into the centre continuously, without a final jump.
    for(double offset:{-.011,-.009,0.,.009,.011}) {
      for(const auto& c:galleryLayout(GalleryView::Collection,18,4,4+offset,1392,690,18))
        if(c.index==4)require(std::abs(c.y-345)<.1F,"Collection card jumps when settling at centre");
    }
    for(double position:{0.,.1,.5,.7,.99,1.,1.8,9.9}) {
      auto ring=galleryLayout(GalleryView::Sandy,40,0,position,1440,1000);
      require(ring.size()==9,"Sandy lost a rear card during rotation");
    }
    for(auto view:{GalleryView::Wall,GalleryView::Hex}) {
      auto grid=galleryLayout(view,40,0,0,1440,1000);
      float low=1000,high=0;std::set<int> rows;
      for(const auto& c:grid){low=std::min(low,c.y-c.height/2);high=std::max(high,c.y+c.height/2);rows.insert(static_cast<int>(c.y));}
      require(rows.size()>=3 && low<30 && high>970,"Grid does not fill the height of its canvas");
      require(galleryLayout(view,7,0,0,1440,1000).back().y>500,"Short library became a single row");
      const auto a=galleryLayout(view,200,0,0,1440,1000,0,false,nullptr,1.0);
      const auto b=galleryLayout(view,200,0,0,1440,1000,0,false,nullptr,1.1);
      require(a.size()<50 && b.size()<50,"Scrolling grid created unbounded cards");
      for(const auto& c:a)if(c.index==12)for(const auto& next:b)if(next.index==12)
        require(next.y<c.y && c.y-next.y<50,"Grid jumped instead of scrolling continuously");
    }
    auto style=defaultLayoutStyle(GalleryView::Depth);style.cardWidth=70;style.cardHeight=90;style.radius=40;
    auto depth=galleryLayout(GalleryView::Depth,40,0,0,1440,1000,0,false,&style);
    require(depth.back().width>1000 && depth.back().height==900 && depth.back().radius==40,"Depth card controls ignored");
    style.cardWidth=90;style.angle=75;style.falloff=0;
    for(const auto& c:galleryLayout(GalleryView::Depth,40,0,0,3840,2160,0,false,&style)) {
      for(float u:{0.F,.4F,1.F}) {
        auto point=c.project(u,.5F);require(point.w>.4F,"Large Depth card crossed the camera plane");
        if(u==.4F)require(c.hit(point.x,point.y).has_value(),"Large Depth card lost hit testing");
      }
    }
    for(auto edge:{"bottom","top","left","right"}) {
      style=defaultLayoutStyle(GalleryView::Hand);style.edge=edge;
      auto fan=galleryLayout(GalleryView::Hand,40,0,0,1440,1000,0,false,&style);auto c=fan.back();
      require(edge==std::string("bottom")?c.y>650:edge==std::string("top")?c.y<350:edge==std::string("left")?c.x<500:c.x>940,"Hand ignores screen edge");
    }
    for(auto size:{std::array{1440.F,1000.F},std::array{800.F,1200.F},std::array{2400.F,700.F}})
      for(auto edge:{"bottom","top","left","right"})for(auto focus:{std::array{50.F,100.F},std::array{50.F,50.F},std::array{-20.F,120.F}})
        for(int count:{1,2,5,40})for(double position:{0.,.25,.99,1.01,-.4}) {
          style=defaultLayoutStyle(GalleryView::Fan);style.edge=edge;style.fanX=focus[0];style.fanY=focus[1];
          // Obsolete geometry must never affect the radial result.
          style.cardHeight=10;style.angle=0;style.radius=80;
          const auto fan=galleryLayout(GalleryView::Fan,count,0,position,size[0],size[1],0,false,&style);
          require(fan.size()==static_cast<std::size_t>(std::min(count,style.fanCount)),"Closed ring split a sector at a fixed seam");
          for(float y=13;y<size[1];y+=83)for(float x=11;x<size[0];x+=91) {
            bool covered=false;for(const auto& c:fan)if(c.hit(x,y))covered=true;
            require(covered,"Radial fan leaves gaps while moving or changing aspect/focus");
          }
          for(const auto& c:fan) {
            require(std::abs((c.radialMax-c.radialMin)*fan.size()-2*3.14159265359F)<.0001F,"Closed ring contains a clipped partial sector");
            const auto tip=c.project(.5F,.5F+c.radialCenter/c.height);
            require(std::abs(tip.x-size[0]*focus[0]/100)<.005F && std::abs(tip.y-size[1]*focus[1]/100)<.005F,"Sector has a different focal point");
          }
        }
    for(int slots:{7,12}) {
      style=defaultLayoutStyle(GalleryView::Fan);style.fanX=style.fanY=50;style.fanCount=slots;
      for(int position:{-2,0,1,41})for(const auto& c:galleryLayout(GalleryView::Fan,40,0,position,1440,1000,0,false,&style))
        require(c.secondaryMix==0,"Settled ring leaves a wallpaper ghosted");
      auto rearColor=[&](double position) {
        const auto ring=galleryLayout(GalleryView::Fan,40,0,position,1440,1000,0,false,&style);
        const float theta=3.14159265359F-(slots%2==0?3.14159265359F/slots:0);
        for(const auto& c:ring)if(c.hit(720+300*std::sin(theta),500-300*std::cos(theta)))
          return c.index*(1-c.secondaryMix)+c.secondaryIndex.value_or(c.index)*c.secondaryMix;
        throw std::runtime_error("Rear sector disappeared");
      };
      require(std::abs(rearColor(.49999)-rearColor(.50001))<.005F,"Recycling causes a discontinuous wallpaper swap");
    }
    style=defaultLayoutStyle(GalleryView::Fan);style.fanX=style.fanY=50;style.fanCount=12;
    auto fan=galleryLayout(GalleryView::Fan,40,0,0,1440,1000,0,false,&style);
    const auto mid=fan.back();auto inside=mid.project(.5F,.4F);
    require(mid.hit(inside.x,inside.y).has_value(),"Sector interior is not selectable");
    style.fanGap=20;style.fanOpening=10;
    fan=galleryLayout(GalleryView::Fan,40,0,0,1440,1000,0,false,&style);
    for(const auto& c:fan)require(!c.hit(720,500),"Centre opening accepts clicks");
    const float seam=15*3.14159265359F/180;
    for(const auto& c:fan)require(!c.hit(720+300*std::sin(seam),500-300*std::cos(seam)),"Explicit gap accepts clicks");
    std::cout<<"Layouts: identity, small libraries, perspective, Fan focus, Globe rotation and shape hit-testing passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
