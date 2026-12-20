#include "gallery_layout.h"
#include <algorithm>
#include <cmath>
namespace ballpaper {
int galleryThumbnailSize(float width,float height,float scale,int sourceWidth,int sourceHeight,int maximum) {
  float pixels=std::max(width,height)*scale;
  if(sourceWidth>0 && sourceHeight>0)
    pixels=std::max(width/sourceWidth,height/sourceHeight)*std::max(sourceWidth,sourceHeight)*scale;
  for(const int tier:{128,256,512,1024,2048})if(pixels<=tier || tier>=maximum)return std::min(tier,maximum);
  return maximum;
}

namespace {
constexpr float pi=3.14159265359F;
GalleryPoint projectLocal(const GalleryCard& card,float px,float py) {
  if(card.rotation==0 && card.yaw==0 && card.depth==0)return {card.x+px,card.y+py,1};
  const float focal=std::max(1200.F,card.width);
  const float perspective=1+(card.depth-std::sin(card.yaw)*px)/focal;
  px*=std::cos(card.yaw);
  return {card.x+(std::cos(card.rotation)*px-std::sin(card.rotation)*py)/perspective,
          card.y+(std::sin(card.rotation)*px+std::cos(card.rotation)*py)/perspective,perspective};
}
}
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
    if(view==GalleryView::Fan){card.rotation-=.25F*arc;card.yaw+=.45F*arc;}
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
      const auto projected=projectLocal(card,
        std::lerp((u-.5F)*card.width,patch.radius*p.x-patch.centerX,patch.amount),
        std::lerp((v-.5F)*card.height,patch.radius*p.y-patch.centerY,patch.amount));
      return Vertex{u,v,p.z,{projected.x,projected.y,projected.w,u,v}};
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
  float px=(u-.5F)*width,py=(v-.5F)*height;
  if(globe) {
    const auto p=globe->point(u,v);
    px=std::lerp(px,globe->radius*p.x-globe->centerX,globe->amount);
    py=std::lerp(py,globe->radius*p.y-globe->centerY,globe->amount);
  }
  return projectLocal(*this,px,py);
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
                                     float width,float height,float angle,bool preview,const LayoutStyle* style,double scrollRow,float displayAspect,GlobePan globePan,float globeZoom,float globeFraction,bool globeMagnify) {
  std::vector<GalleryCard> cards;
  if(!count || width<=0 || height<=0) return cards;
  const auto settings=style?*style:defaultLayoutStyle(view);
  const bool separate=hasPreviewCard(view) && settings.separatePreview;
  if(preview || (count==1 && view!=GalleryView::Fan && view!=GalleryView::Globe && !separate)) return {{selected,width/2,height/2,width*.92F,height*.94F,0,0,0,1,100,0,0,0,settings.radius}};
  if(view==GalleryView::Globe) {
    GlobeGrid grid(count);
    // A magnified globe keeps its size and enlarges its surface, so zooming never breaks the sphere's rim.
    if(globeMagnify)grid.cellAngle*=globeZoom;
    const float radius=std::min(width,height)*globeFraction*(globeMagnify?1:globeZoom);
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
MoonArcGeometry moonArc(int arc,float width,float height,float globeRadius) {
  MoonArcGeometry g;g.centreX=width/2;g.centreY=height/2;g.maxRadius=globeRadius*.085F;
  g.orbit=globeRadius*1.05F+g.maxRadius;
  // Degrees, counter-clockwise from the right; each arc runs left to right or top to bottom.
  constexpr std::array<std::array<float,2>,3> spans{{{128,52},{136,224},{44,-44}}};
  const auto& span=spans[std::clamp(arc,0,2)];
  g.start=span[0]*pi/180;g.end=span[1]*pi/180;g.length=std::abs(g.end-g.start)*g.orbit;
  return g;
}
float moonRingRadius(float width,float height,float globeRadius) {
  // The outermost moon edge sits at 1.22 globe radii (1.05 orbit gap plus two maximum moon radii); 44 px keeps the row header.
  return std::max(1.F,std::min(globeRadius,(std::min(width,height)*.5F-44)/1.22F));
}
float moonGlobeFraction(float width,float height) {
  const float side=std::max(1.F,std::min(width,height));
  return std::clamp(moonRingRadius(width,height,side)/side,.1F,globeFractionWithMoons);
}
namespace {
struct MoonRun { std::vector<float> radius,along;float total=0; };
// Colour and look-alike groups are few, so their arcs shrink to fit; only tags scroll.
MoonRun moonRun(const MoonArcInput& input,const MoonArcGeometry& g,bool fit) {
  MoonRun run;std::size_t most=1;for(auto c:input.counts)most=std::max(most,c);
  const float smallest=g.maxRadius*.45F,gap=g.maxRadius*.35F;
  for(std::size_t i=0;i<input.ids.size();++i) {
    const float share=std::log1p(float(i<input.counts.size()?input.counts[i]:0))/std::log1p(float(most));
    const float r=smallest+(g.maxRadius-smallest)*std::clamp(share,0.F,1.F);
    run.along.push_back(run.radius.empty()?r:run.along.back()+run.radius.back()+gap+r);
    run.radius.push_back(r);
  }
  run.total=run.radius.empty()?0:run.along.back()+run.radius.back();
  if(fit && run.total>g.length) {
    const float shrink=g.length/run.total;
    for(auto& r:run.radius)r*=shrink;
    for(auto& a:run.along)a*=shrink;
    run.total=g.length;
  }
  return run;
}
}
float moonScrollLimit(const MoonArcInput& arc,float width,float height,float globeRadius,int index) {
  const auto g=moonArc(index,width,height,globeRadius);
  return std::max(0.F,moonRun(arc,g,index!=1).total-g.length);
}
std::vector<Moon> moonLayout(const std::array<MoonArcInput,3>& arcs,float width,float height,float globeRadius) {
  std::vector<Moon> moons;
  for(int arc=0;arc<3;++arc) {
    const auto g=moonArc(arc,width,height,globeRadius);const auto run=moonRun(arcs[arc],g,arc!=1);
    const float limit=std::max(0.F,run.total-g.length),scroll=std::clamp(arcs[arc].scroll,0.F,limit);
    const float offset=limit>0?-scroll:(g.length-run.total)/2,taper=g.maxRadius*2.2F;
    // Each end tapers only while something is hidden past it, so a resting arc keeps full-size moons.
    const float before=std::clamp(scroll/taper,0.F,1.F),after=std::clamp((limit-scroll)/taper,0.F,1.F);
    for(std::size_t i=0;i<run.radius.size();++i) {
      const float u=run.along[i]+offset;
      auto ease=[](float t){t=std::clamp(t,0.F,1.F);return t*t*(3-2*t);};
      const float f=std::lerp(1.F,ease(u/taper),before)*std::lerp(1.F,ease((g.length-u)/taper),after);
      if(f<=.02F || u<-g.maxRadius || u>g.length+g.maxRadius)continue;
      const float angle=g.start+(g.end-g.start)*std::clamp(u/g.length,0.F,1.F);
      moons.push_back({arcs[arc].ids[i],arc,g.centreX+g.orbit*std::cos(angle),g.centreY-g.orbit*std::sin(angle),run.radius[i]*f,f});
    }
  }
  return moons;
}
std::optional<int> moonArcAt(float x,float y,float width,float height,float globeRadius) {
  for(int arc=0;arc<3;++arc) {
    const auto g=moonArc(arc,width,height,globeRadius);
    const float dx=x-g.centreX,dy=g.centreY-y;
    if(std::abs(std::hypot(dx,dy)-g.orbit)>g.maxRadius*1.6F)continue;
    float angle=std::atan2(dy,dx);const float low=std::min(g.start,g.end),high=std::max(g.start,g.end);
    if(angle<low)angle+=2*pi;
    if(angle>=low-.05F && angle<=high+.05F)return arc;
  }
  return {};
}
}
