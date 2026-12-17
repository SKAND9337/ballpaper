#include "gallery_layout.h"
#include <algorithm>
#include <cmath>
namespace ballpaper {
namespace { constexpr float pi=3.14159265359F; }
float departureExpansion(float progress) {
  // Leave a readable beat for the surrounding cards to separate before zooming.
  const float t=std::clamp((progress-.25F)/.75F,0.F,1.F);
  return t*t*(3-2*t);
}
GalleryCard departingCard(const GalleryCard& source,GalleryView view,bool chosen,float progress,float width,float height) {
  auto card=source;
  const auto smooth=[](float t){t=std::clamp(t,0.F,1.F);return t*t*(3-2*t);};
  const float t=std::clamp(progress,0.F,1.F);
  if(chosen) {
    // First isolate the selection, then carry its existing plane into the desktop.
    const float move=departureExpansion(t),flatten=smooth((t-.55F)/.45F);
    card.x=std::lerp(source.x,width/2,move);card.y=std::lerp(source.y,height/2,move);
    card.width=std::lerp(source.width,width,move);card.height=std::lerp(source.height,height,move);
    if(source.shape==1) {
      card.slope=source.slope*(1-move);card.sliceWidth=std::lerp(source.sliceWidth,width,move);
      card.width=card.sliceWidth+std::abs(card.slope)*card.height;
    }
    card.rotation=source.rotation*(1-move);card.yaw=source.yaw*(1-move);card.depth=source.depth*(1-move);
    const float arc=t<1?std::sin(pi*move):0;
    if(view==GalleryView::Hex)card.rotation+=2*pi*move;
    if(view==GalleryView::Sandy)card.rotation+=.28F*arc;
    if(view==GalleryView::Depth)card.yaw-=.18F*arc;
    if(view==GalleryView::Collection)card.y-=height*.08F*arc;
    if(card.globe)card.globe->amount=source.globe->amount*(1-move);
    card.radius=source.radius*(1-flatten);card.unfold=flatten;
    card.alpha=std::lerp(source.alpha,1.F,smooth(t/.2F));
    card.secondaryMix=source.secondaryMix*(1-smooth(t/.2F));
  } else {
    const float delay=std::fmod(static_cast<float>(source.index)*.137F,.06F);
    const float leave=smooth((t-delay)/.38F);
    card.alpha*=1-leave;
    switch(view) {
      case GalleryView::Hex:card.y+=height*leave*leave;card.rotation+=(source.index%2?1:-1)*leave*.8F;break;
      case GalleryView::Wall:card.y+=height*.32F*leave;card.depth+=700*leave;break;
      case GalleryView::Depth:card.depth+=1600*leave;card.x+=(source.x-width/2)*leave;break;
      case GalleryView::Sandy:card.x+=(source.x-width/2)*leave;card.y+=(source.y-height/2)*leave;card.rotation+=leave;break;
      case GalleryView::Hand:card.y+=height*.65F*leave;card.rotation+=(source.x<width/2?-1:1)*leave*.5F;break;
      case GalleryView::Collection:card.x+=(source.x<width/2?-1:1)*width*.65F*leave;break;
      case GalleryView::Fan:card.rotation+=(source.x<width/2?-1:1)*leave*.6F;card.y+=height*.35F*leave;break;
      case GalleryView::Globe:case GalleryView::Slices:break;
    }
  }
  return card;
}
GalleryCard departingEffectCard(const GalleryCard& source,std::string_view effect,GalleryView picker,float progress,float width,float height) {
  if(effect!="crossfade")return departingCard(source,departureMotion(effect,picker),false,progress,width,height);
  auto card=source;const float t=std::clamp(progress,0.F,1.F);
  // Exactly the basic Crossfade shader's image-to-transparent interpolation.
  card.alpha*=1-t*t*(3-2*t);return card;
}
std::vector<float> cardMesh(const GalleryCard& card,float padding,float pixelScale) {
  std::vector<float> vertices;
  if(card.globe) {
    // Curved tiles, with horizon clipping before projection. UVs stay on each photo.
    const auto& patch=*card.globe;
    struct Vertex {float u,v,z;std::array<float,5> projected;};
    auto vertex=[&](float u,float v){
      const auto p=patch.point(u,v);
      return Vertex{u,v,p.z,{
        card.x+std::lerp((u-.5F)*card.width,patch.radius*p.x-patch.centerX,patch.amount),
        card.y+std::lerp((v-.5F)*card.height,patch.radius*p.y-patch.centerY,patch.amount),1,u,v}};
    };
    auto emit=[&](const Vertex& v){vertices.insert(vertices.end(),v.projected.begin(),v.projected.end());};
    // Bound curvature error in physical pixels. Tiny tiles in large libraries
    // need far fewer triangles than the broad patches in a short library.
    const float detail=std::sqrt(std::max(1.F,patch.radius*pixelScale)/.8F);
    const int steps=std::clamp(int(std::ceil(patch.cellAngle*detail)),2,12);
    vertices.reserve(static_cast<std::size_t>(steps) * steps * 30);
    std::array<Vertex,33*33> lattice;
    for(int y=0;y<=steps;++y)for(int x=0;x<=steps;++x)
      lattice[y*(steps+1)+x]=vertex(float(x)/steps,float(y)/steps);
    for(int y=0;y<steps;++y)for(int x=0;x<steps;++x) {
      const auto a=lattice[y*(steps+1)+x],b=lattice[y*(steps+1)+x+1],
        c=lattice[(y+1)*(steps+1)+x],e=lattice[(y+1)*(steps+1)+x+1];
      for(auto triangle:{std::array{a,b,c},std::array{c,b,e}}) {
        // Clipping a triangle against one plane produces at most four vertices.
        std::array<Vertex,4> polygon;std::size_t size=0;
        for(int i=0;i<3;++i) {
          const auto from=triangle[i],to=triangle[(i+1)%3];
          if(from.z>=0 || patch.amount<.9999F)polygon[size++]=from;
          if((from.z>=0)!=(to.z>=0) && patch.amount>=.9999F) {
            const float t=from.z/(from.z-to.z);
            polygon[size++]=vertex(std::lerp(from.u,to.u,t),std::lerp(from.v,to.v,t));
          }
        }
        for(std::size_t i=1;i+1<size;++i){emit(polygon[0]);emit(polygon[i]);emit(polygon[i+1]);}
      }
    }
    return vertices;
  }
  vertices.reserve(30);
  for(const auto uv:std::array<std::array<float,2>,6>{{{-padding,-padding},{1+padding,-padding},{-padding,1+padding},{-padding,1+padding},{1+padding,-padding},{1+padding,1+padding}}}) {
    const auto point=card.project(uv[0],uv[1]);
    vertices.insert(vertices.end(),{point.x,point.y,point.w,uv[0],uv[1]});
  }
  return vertices;
}
GalleryPoint GalleryCard::project(float u,float v) const {
  if(globe) {
    const auto p=globe->point(u,v);
    return {x+std::lerp((u-.5F)*width,globe->radius*p.x-globe->centerX,globe->amount),
            y+std::lerp((v-.5F)*height,globe->radius*p.y-globe->centerY,globe->amount),1};
  }
  float px=(u-.5F)*width,py=(v-.5F)*height;
  const float focal=std::max(1200.F,width);
  const float perspective=1+(depth-std::sin(yaw)*px)/focal;
  px*=std::cos(yaw);
  return {x+(std::cos(rotation)*px-std::sin(rotation)*py)/perspective,
          y+(std::sin(rotation)*px+std::cos(rotation)*py)/perspective,perspective};
}
std::optional<std::array<float,2>> GalleryCard::hit(float px,float py) const {
  if(globe) {
    const float sx=(px-x+globe->centerX)/globe->radius,sy=(py-y+globe->centerY)/globe->radius;
    const float d=sx*sx+sy*sy;if(d>1)return {};
    // Invert the lens: angular distance from the centre along the same bearing.
    const float r=std::sqrt(d),scale=r>.000001F?std::asin(std::min(1.F,r))/r/globe->cellAngle:1/globe->cellAngle;
    const float u=sx*scale-globe->offsetX+.5F,v=sy*scale-globe->offsetY+.5F;
    // Rounding must not leave a point on a shared edge outside both neighbours.
    constexpr float edge=.0001F;
    if(u<-edge || u>1+edge || v<-edge || v>1+edge)return {};
    return std::array{std::clamp(u,0.F,1.F),std::clamp(v,0.F,1.F)};
  }
  // Invert the same projected plane used for rendering, including perspective.
  float dx=px-x,dy=py-y;
  const float focal=std::max(1200.F,width);
  const float rx=std::cos(rotation)*dx+std::sin(rotation)*dy;
  const float ry=-std::sin(rotation)*dx+std::cos(rotation)*dy;
  const float divisor=std::cos(yaw)+rx*std::sin(yaw)/focal;
  if (std::abs(divisor)<.001F) return {};
  const float lx=rx*(1+depth/focal)/divisor;
  const float ly=ry*(1+(depth-std::sin(yaw)*lx)/focal);
  if (std::abs(lx)>width/2 || std::abs(ly)>height/2) return {};
  if (shape==1 && std::abs(lx-slope*ly)>sliceWidth/2) return {};
  if (shape==2 && std::abs(lx)+std::abs(ly)*width/(2*height)>width/2) return {};
  if (shape==5) {
    const float outward=radialCenter-ly,r=std::hypot(lx,outward);
    const float angle=std::atan2(lx,outward),mid=(radialMin+radialMax)/2,half=(radialMax-radialMin)/2;
    const float side=r*std::sin(std::clamp(std::abs(angle-mid)-half,-pi/2,pi/2));
    if(r<radialInner || r>radialOuter || side+radialGap/2>.001F)return {};
  }
  if (shape==0) {
    const float r=std::min({radius,width/2,height/2});
    float qx=std::max(0.F,std::abs(lx)-width/2+r),qy=std::max(0.F,std::abs(ly)-height/2+r);
    if (qx*qx+qy*qy>r*r) return {};
  }
  return std::array{lx/width+.5F,ly/height+.5F};
}
int galleryColumns(GalleryView view,float width,const LayoutStyle* style,std::size_t count) {
  (void)width;
  int columns=(style?*style:defaultLayoutStyle(view)).columns;
  // Even a short library uses multiple rows, rather than a single filmstrip.
  if(count>1)columns=std::min(columns,std::max(2,static_cast<int>((count+1)/2)));
  return columns;
}
int galleryCapacity(GalleryView view,float width,float height,const LayoutStyle* style,std::size_t count) {
  (void)height;
  if(view==GalleryView::Wall || view==GalleryView::Hex) {
    int columns=galleryColumns(view,width,style,count),rows=(style?*style:defaultLayoutStyle(view)).rows;
    if(count>1)rows=std::min(rows,std::max(2,static_cast<int>((count+columns-1)/columns)));
    return columns*rows;
  }
  return view==GalleryView::Collection || view==GalleryView::Sandy?9:7;
}
std::vector<GalleryCard> galleryLayout(GalleryView view,std::size_t count,std::size_t selected,double position,
                                     float width,float height,float angle,bool preview,const LayoutStyle* style,double scrollRow,float displayAspect,GlobePan globePan,float globeZoom) {
  std::vector<GalleryCard> cards;
  if(!count || width<=0 || height<=0) return cards;
  const auto settings=style?*style:defaultLayoutStyle(view);
  const bool separate=hasPreviewCard(view) && settings.separatePreview;
  if(preview || (count==1 && view!=GalleryView::Fan && view!=GalleryView::Globe && !separate)) return {{selected,width/2,height/2,width*.92F,height*.94F,0,0,0,1,100,0,0,0,settings.radius}};
  if(view==GalleryView::Globe) {
    const GlobeGrid grid(count);
    const float radius=std::min(width,height)*.46F*globeZoom;
    // Include cells crossing the rim; the mesh clips triangles at z=0.
    const float reach=pi/2/grid.cellAngle+1;
    for(int row=int(std::floor(globePan.y-reach));row<=int(std::ceil(globePan.y+reach));++row)
      for(int column=int(std::floor(globePan.x-reach));column<=int(std::ceil(globePan.x+reach));++column) {
        GlobePatch patch;patch.radius=radius;patch.cellAngle=grid.cellAngle;
        patch.offsetX=column-globePan.x;patch.offsetY=row-globePan.y;patch.slot=grid.slot(column,row);
        if(std::hypot(patch.offsetX,patch.offsetY)>reach)continue;
        const auto center=patch.point(.5F,.5F);
        const float side=radius*grid.cellAngle;
        // A zoomed globe overflows the screen; tiles beyond it cost draws and decodes.
        if(std::abs(radius*center.x)>width/2+side || std::abs(radius*center.y)>height/2+side)continue;
        GalleryCard c;c.index=grid.index(patch.slot,count);
        c.x=width/2+radius*center.x;c.y=height/2+radius*center.y;
        c.width=c.height=side;c.shape=6;c.radius=0;c.z=center.z;
        patch.centerX=radius*center.x;patch.centerY=radius*center.y;c.globe=patch;
        cards.push_back(c);
      }
    std::stable_sort(cards.begin(),cards.end(),[](auto& a,auto& b){return a.z<b.z;});
    return cards;
  }
  const bool side=view==GalleryView::Hand && (settings.edge=="left" || settings.edge=="right");
  const float along=side?height:width,normal=side?width:height;
  float previewWidth=along*settings.previewWidth/100,previewHeight=normal*settings.previewHeight/100;
  if(settings.previewAspect!="free") {
    float ratio=displayAspect>0?displayAspect:width*settings.height/(100*height);
    if(settings.previewAspect!="display") {
      const auto colon=settings.previewAspect.find(':');
      if(colon!=std::string::npos)ratio=std::stof(settings.previewAspect.substr(0,colon))/std::stof(settings.previewAspect.substr(colon+1));
    }
    if(side)ratio=1/ratio;
    // Width and height form a bounding box, so locked ratios also fit short bands.
    previewWidth=std::min(previewWidth,previewHeight*ratio);
    previewHeight=previewWidth/ratio;
  }
  const int capacity=galleryCapacity(view,width,height,&settings,count);
  if(view==GalleryView::Fan) {
    const int slots=std::min(static_cast<int>(count),settings.fanCount);
    const float spread=settings.fanSpread*pi/180,step=spread/slots,half=step/2;
    const float fx=width*settings.fanX/100,fy=height*settings.fanY/100;
    const float outer=std::hypot(std::max(std::abs(fx),std::abs(width-fx)),std::max(std::abs(fy),std::abs(height-fy)))+4;
    const float inner=std::min(outer-1,std::min(width,height)*settings.fanOpening/100);
    const float near=half>pi/2?outer*std::cos(half):inner*std::cos(half),center=(outer+near)/2;
    const float base=fanDirectionDegrees(settings)*pi/180;
    const bool closed=settings.fanSpread>=359.999F;
    // A full circle has no clipping seam: render exactly N complete sectors.
    // New library items blend into whole rear sectors as they recycle. An open
    // arc instead clips overscan against its two intentional endpoints.
    const int first=closed?static_cast<int>(std::floor(position+.5))-slots/2:static_cast<int>(std::floor(position-slots/2.F-.5F));
    const int last=closed?first+slots-1:static_cast<int>(std::ceil(position+slots/2.F+.5F));
    for(int i=first;i<=last;++i) {
      const float offset=static_cast<float>(i-position)*step;
      const float low=closed?-half:std::max(-half,-spread/2-offset),high=closed?half:std::min(half,spread/2-offset);
      if(high-low<.00001F)continue;
      GalleryCard c;c.index=(i%static_cast<int>(count)+count)%count;c.shape=5;c.radius=0;c.z=100-std::abs(i-position);
      c.width=2*outer*(half>=pi/2?1.F:std::sin(half));c.height=outer-near;c.rotation=base+offset;
      c.x=fx+std::sin(c.rotation)*center;c.y=fy-std::cos(c.rotation)*center;
      c.radialInner=inner;c.radialOuter=outer;c.radialCenter=center;c.radialMin=low;c.radialMax=high;c.radialGap=settings.fanGap;
      // Recycling is centred between settled selections, so resting slices
      // always show one wallpaper rather than a permanently blended image.
      const double rear=i-position+(slots%2==0?.5:0);
      if(closed && count>static_cast<std::size_t>(slots) && std::abs(rear)>slots/2.F-1.5F) {
        const int other=i+(rear>0?-slots:slots);
        c.secondaryIndex=(other%static_cast<int>(count)+count)%count;
        const float t=std::clamp(static_cast<float>(std::abs(rear))-(slots/2.F-.5F),0.F,1.F);
        c.secondaryMix=t*t*(3-2*t);
      }
      cards.push_back(c);
    }
    std::stable_sort(cards.begin(),cards.end(),[](auto& a,auto& b){return a.z<b.z;});
    return cards;
  }
  if(view==GalleryView::Wall || view==GalleryView::Hex) {
    int columns=galleryColumns(view,width,&settings,count),rows=std::max(1,capacity/columns);
    const bool scrolling=scrollRow>=0;
    const int first=scrolling?std::max(0,static_cast<int>(std::floor(scrollRow))-1)*columns:static_cast<int>(selected)/capacity*capacity;
    const int last=scrolling?std::min(static_cast<int>(count),(static_cast<int>(std::ceil(scrollRow))+rows+2)*columns):std::min(static_cast<int>(count),first+capacity);
    const float gap=std::min({settings.gap,width/(columns*2.F),height/(rows*2.F)});
    const float cellWidth=view==GalleryView::Hex?(width-gap)/(.75F*columns+.25F):(width-gap)/columns;
    const float cellHeight=view==GalleryView::Hex?(height-gap)/(rows+.5F):(height-gap)/rows;
    for(int slot=0;first+slot<last;++slot) {
      int col=slot%columns;float row=scrolling?static_cast<float>((first+slot)/columns-scrollRow):static_cast<float>(slot/columns);
      GalleryCard c;c.radius=settings.radius;c.index=first+slot;c.width=cellWidth-gap;c.height=cellHeight-gap;
      c.x=gap/2+cellWidth/2+col*cellWidth*(view==GalleryView::Hex?.75F:1.F);
      c.y=gap/2+cellHeight/2+row*cellHeight+(view==GalleryView::Hex && col%2?cellHeight*.5F:0);
      c.shape=view==GalleryView::Hex?2:0;c.z=slot;cards.push_back(c);
    }
    return cards;
  }
  // A bounded neighbourhood avoids duplicate wallpaper identities in small libraries.
  int visible=std::min(static_cast<int>(count),capacity+(view==GalleryView::Sandy?0:2));
  int begin=static_cast<int>(std::floor(position))-(visible-1)/2;
  int end=begin+visible;
  for(int i=begin;i<end;++i) {
    float d=static_cast<float>(i-position),a=std::abs(d);
    const float focus=1-std::clamp(a,0.F,1.F),blend=separate?focus*focus*(3-2*focus):0;
    const float cardWidth=std::lerp(along*settings.cardWidth/100,previewWidth,blend);
    const float cardHeight=std::lerp(normal*settings.cardHeight/100,previewHeight,blend);
    GalleryCard c;c.radius=settings.radius;c.index=(i%static_cast<int>(count)+count)%count;c.z=100-a;c.x=width/2;c.y=height/2;
    if(view==GalleryView::Slices) {
      c.slope=std::tan(angle*pi/180);c.shape=1;c.height=height*.93F;
      float small=(width+std::abs(c.slope)*c.height-12*4)/6.4F;
      auto slice=carouselSlice(i,position,width/2,std::max(30.F,small),12);
      c.x=slice.center;c.sliceWidth=slice.width;c.width=c.sliceWidth+std::abs(c.slope)*c.height;
      c.alpha=1;
    } else if(view==GalleryView::Depth) {
      c.width=cardWidth;c.height=cardHeight;
      c.x+=d*(width*settings.cardWidth/100*.28F+settings.gap);c.y-=a*height*.045F;c.depth=a*settings.falloff;
      c.yaw=std::min(settings.angle,75.F)*pi/180*std::tanh(d);c.alpha=std::max(.22F,1-a*.15F);
    } else if(view==GalleryView::Sandy) {
      float theta=pi/2+d*(2*pi/std::min<std::size_t>(9,count));
      c.x+=std::cos(theta)*width*settings.ringWidth/200;c.y+=std::sin(theta)*height*settings.ringHeight/200;
      float scale=.65F+.35F*(std::sin(theta)+1)/2;
      c.width=cardWidth*scale;c.height=cardHeight*scale;
      c.rotation=std::cos(theta)*settings.angle*pi/180;c.z=std::sin(theta)*10;c.alpha=.65F+.35F*scale;
    } else if(view==GalleryView::Hand) {
      c.width=cardWidth;c.height=cardHeight;
      const float step=along*settings.cardWidth/100*.38F+settings.gap;
      const float turn=settings.angle*pi/180/std::max(1,visible-1),theta=d*turn;
      const float radius=turn>.001F?step/turn:0;
      const float offset=turn>.001F?radius*std::sin(theta):d*step;
      const float arc=turn>.001F?radius*(1-std::cos(theta)):0;
      const float inset=c.height*.48F-arc;
      c.x=width/2+offset;c.y=height-inset;c.rotation=theta;
      if(settings.edge=="top"){c.y=inset;c.rotation=-theta;}
      if(settings.edge=="left"){c.x=inset;c.y=height/2+offset;c.rotation=pi/2-theta;}
      if(settings.edge=="right"){c.x=width-inset;c.y=height/2+offset;c.rotation=theta-pi/2;}
    } else {
      c.width=cardWidth;c.height=cardHeight;
      const float spread=std::min(a,1.F),ease=spread*spread*(3-2*spread);
      c.x+=d*(width*settings.cardWidth/100*.36F+settings.gap);c.y+=std::sin(c.index*2.4F)*height*.17F*ease;
      c.rotation=std::sin(c.index*7.13F)*settings.angle*pi/180*std::min(a,1.F);c.depth=a*80;
      c.alpha=std::max(.5F,1-a*.09F);
    }
    cards.push_back(c);
  }
  std::stable_sort(cards.begin(),cards.end(),[](auto& a,auto& b){return a.z<b.z;});
  return cards;
}
}
