#include "layout_editor.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace ballpaper {
LayoutStyle editorStyle(const LayerConfig& config, int index) {
  auto s = config.layouts.at(index);
  if (index == 0) {
    s.height=config.height; s.position=config.position; s.gap=config.gap;
    s.angle=config.angle; s.radius=config.radius; s.borderWidth=config.borderWidth; s.borderColor=config.borderColor;s.borderThemeRole=config.borderThemeRole;
  }
  return s;
}
PlacementRect editorBand(const LayerConfig& config, int index) {
  const auto s = editorStyle(config,index);
  return {0, (1-s.height/100)*s.position/100, 1, s.height/100};
}
void placeLayout(LayerConfig& config, int index, PlacementTool tool, float x, float y, float displayWidth, float displayHeight) {
  x=std::clamp(x,0.F,1.F); y=std::clamp(y,0.F,1.F);
  auto& s=config.layouts.at(index);
  auto& height=index==0?config.height:s.height;
  auto& position=index==0?config.position:s.position;
  const auto band=editorBand(config,index);
  float localY=std::clamp((y-band.y)/band.height,0.F,1.F);
  switch(tool) {
    case PlacementTool::Aim: {
      if(index!=7)return;
      const float dx=(x-s.fanX/100)*displayWidth;
      const float dy=(y-band.y-band.height*s.fanY/100)*displayHeight;
      if(std::hypot(dx,dy)<.001F)return;
      const float degrees=std::atan2(dx,-dy)*180/3.14159265359F;
      s.fanRotation=std::fmod(degrees-fanBaseDegrees(s)+720.F,360.F);
      break;
    }
    case PlacementTool::Move:
      if(index==7){s.fanX=x*100;s.fanY=localY*100;}
      else position=height>=99.99F?50:std::clamp((y-height/200)/(1-height/100)*100,0.F,100.F);
      break;
    case PlacementTool::Height: {
      // Resize symmetrically about the existing band's centre, then clamp to the screen.
      const float centre=band.y+band.height/2;
      height=std::clamp(2*std::abs(y-centre)*100,10.F,100.F);
      position=height>=99.99F?50:std::clamp((centre-height/200)/(1-height/100)*100,0.F,100.F);
      break;
    }
    case PlacementTool::Cards:
      // Hand width runs along its selected screen edge.
      if(index==5 && (s.edge=="left" || s.edge=="right"))std::swap(x,localY);
      if(s.independentCardSize) {
        s.cardWidth=std::clamp(2*std::abs(x-.5F)*100,10.F,90.F);
        s.cardHeight=std::clamp(2*std::abs(localY-.5F)*100,10.F,100.F);
      } else {
        const float ratio=s.cardHeight/s.cardWidth;
        s.cardWidth=std::clamp(2*std::max(std::abs(x-.5F),std::abs(localY-.5F)/ratio)*100,std::max(10.F,10.F/ratio),std::min(90.F,100.F/ratio));
        s.cardHeight=std::clamp(s.cardWidth*ratio,10.F,100.F);
      }
      break;
    case PlacementTool::Ring:
      s.ringWidth=std::clamp(std::abs(x-.5F)*100,10.F,90.F);
      s.ringHeight=std::clamp(std::abs(localY-.5F)*100,10.F,90.F);
      break;
    case PlacementTool::Angle: {
      auto& angle=index==0?config.angle:s.angle;
      // Horizontal drag uses an angle scale: left is minimum, right is maximum.
      if(index==7)s.fanSpread=30+x*330;
      else angle=index==0?-35+x*70:x*(index==1?75:index==5?160:45);
      break;
    }
  }
}
std::string_view layoutDescription(int index) {
  constexpr std::array descriptions{"Tall, sliding strips", "Cards stacked in perspective", "A clear, rectangular grid", "A honeycomb of images", "Cards around a floating ring", "Cards fanned from a screen edge", "An overlapping photo spread", "Wallpaper slices around a focal point", "A globe you can drag to rotate"};
  return descriptions.at(index);
}
std::string_view placementHelp(int index, PlacementTool tool) {
  switch(tool) {
    case PlacementTool::Aim:return "Click or drag toward the place the fan should face.";
    case PlacementTool::Move:return index==7?"Drag the crosshair to place the fan's centre.":"Drag up or down to move the picker on your screen.";
    case PlacementTool::Height:return "Drag outward for a taller picker, inward for a shorter one.";
    case PlacementTool::Cards:return "Drag outward for larger cards, inward for smaller ones.";
    case PlacementTool::Angle:return index==7?"Drag left for a narrow fan, right for a full circle.":"Drag left or right to change the angle.";
    case PlacementTool::Ring:return "Drag outward to widen or deepen the ring.";
  }
  return {};
}
std::string_view settingHelp(std::string_view label) {
  if(label=="Frozen desktop frost")return "Freeze and frost your desktop behind every fullscreen picker.";
  if(label=="Picker height")return "How much of your screen the picker covers.";
  if(label=="Picker position")return "0% is the top of the screen, 100% is the bottom.";
  if(label=="Card sizing")return "Keep the card shape, or set width and height separately.";
  if(label=="Card size")return "Width and height change together.";
  if(label=="Card width")return "Width of the cards.";
  if(label=="Card height")return "Height of the cards within the picker.";
  if(label=="Selected size")return "How large the selected wallpaper is beside the others.";
  if(label=="Selected shape")return "The selected card keeps this shape at any size.";
  if(label=="Selected scale")return "Width and height change together.";
  if(label=="Selected width")return "Width of the selected card.";
  if(label=="Selected height")return "Height of the selected card within the picker.";
  if(label=="Ring width" || label=="Ring height")return "Size of the ring that carries the cards.";
  if(label=="Columns")return "Wallpapers across each row.";
  if(label=="Rows")return "Rows visible at once.";
  if(label=="Screen edge")return "The edge the wallpapers open from.";
  if(label=="Horizontal position" || label=="Vertical position")return "Where the fan's centre sits on the picker.";
  if(label=="Spread")return "How far the fan opens. 360° is a full circle.";
  if(label=="Aim angle")return "0° points up, 90° right, 180° down, 270° left.";
  if(label=="Wallpaper count")return "Slices shown at once.";
  if(label=="Centre opening")return "Empty space where the slices meet.";
  if(label=="Depth falloff")return "How quickly cards recede behind the selected one.";
  if(label=="Perspective angle")return "How far the stack turns away from you.";
  if(label=="Curve angle")return "How widely the cards bend around their edge.";
  if(label=="Slice angle" || label=="Card tilt")return "How far the wallpapers lean.";
  if(label=="Corner radius")return "0 keeps the corners square.";
  if(label=="Border width")return "0 hides the border.";
  if(label=="Border colour")return "A fixed colour, or one that follows your theme.";
  if(label=="Departure effect")return "How the wallpapers you didn't choose leave.";
  if(label=="Departure duration")return "Runs at the same time as the expansion.";
  if(label=="Expansion effect")return "How the chosen wallpaper grows to fill the screen.";
  if(label=="Expansion duration")return "Time to fill the screen.";
  if(label=="Page turns (180°)")return "1 turn = 180°. Individual slat spin stays the same.";
  if(label=="Fullscreen hold")return "Pause before your windows return.";
  return "Space between wallpapers.";
}
namespace {
class DiagramProgram final:public RenderExtension {
public:
  ShaderProgram shader;
  void destroy() override {shader.destroy();}
  void abandon() noexcept override {shader.abandon();}
  void init() {
    if(shader.isValid())return;
    shader.create(R"(precision highp float; attribute vec2 point; uniform mat3 transform;
      uniform vec2 surface_size; void main(){vec2 p=(transform*vec3(point,1.)).xy/surface_size;
      gl_Position=vec4(p.x*2.-1.,1.-p.y*2.,0.,1.);})",
      R"(precision mediump float; uniform vec4 color; void main(){gl_FragColor=color;})");
  }
};
std::vector<float> roundCorners(const std::vector<float>& points,float radius) {
  const std::size_t count=points.size()/2;
  std::vector<float> result;
  for(std::size_t i=0;i<count;++i) {
    const std::size_t before=(i+count-1)%count,after=(i+1)%count;
    const float x=points[i*2],y=points[i*2+1];
    const float ax=points[before*2]-x,ay=points[before*2+1]-y,bx=points[after*2]-x,by=points[after*2+1]-y;
    const float a=std::hypot(ax,ay),b=std::hypot(bx,by);
    if(a<.01F || b<.01F){result.push_back(x);result.push_back(y);continue;}
    const float from=std::min(radius,a/2)/a,to=std::min(radius,b/2)/b;
    for(int step=0;step<=4;++step) {
      const float t=step/4.F,start=(1-t)*(1-t)*from,end=t*t*to;
      result.push_back(x+ax*start+bx*end);result.push_back(y+ay*start+by*end);
    }
  }
  return result;
}
// Triangles for a border of one width just inside a closed outline.
std::vector<float> borderRing(const std::vector<float>& outline,float width) {
  std::vector<std::array<float,2>> points;
  auto far=[](const auto& a,const auto& b){return std::hypot(a[0]-b[0],a[1]-b[1])>=.01F;};
  for(std::size_t i=0;i<outline.size();i+=2) {
    const std::array point{outline[i],outline[i+1]};
    if(points.empty() || far(points.back(),point))points.push_back(point);
  }
  while(points.size()>1 && !far(points.back(),points.front()))points.pop_back();
  if(points.size()<3)return {};
  float area=0,length=0;
  for(std::size_t i=0;i<points.size();++i) {
    const auto &a=points[i],&b=points[(i+1)%points.size()];
    area+=(a[0]*b[1]-b[0]*a[1])/2;length+=std::hypot(b[0]-a[0],b[1]-a[1]);
  }
  // A card thinner than two borders is all border.
  width=std::min(width,std::abs(area)/length)*(area<0?-1:1);
  auto normal=[&](std::size_t i){
    const auto &a=points[i],&b=points[(i+1)%points.size()];const float edge=std::hypot(b[0]-a[0],b[1]-a[1]);
    return std::array{-(b[1]-a[1])/edge,(b[0]-a[0])/edge};
  };
  std::vector<std::array<float,2>> inner;
  for(std::size_t i=0;i<points.size();++i) {
    const auto a=normal((i+points.size()-1)%points.size()),b=normal(i);
    const float scale=width/std::max(.25F,1+a[0]*b[0]+a[1]*b[1]);
    inner.push_back({points[i][0]+(a[0]+b[0])*scale,points[i][1]+(a[1]+b[1])*scale});
  }
  std::vector<float> ring;
  for(std::size_t i=0;i<points.size();++i) {
    const auto next=(i+1)%points.size();
    for(const auto& p:{points[i],points[next],inner[i],inner[i],points[next],inner[next]})ring.insert(ring.end(),p.begin(),p.end());
  }
  return ring;
}
}
void LayoutDiagramNode::draw(RenderBackend& backend,const CustomDrawContext& c) const {
  auto& program=backend.extension<DiagramProgram>();program.init();const auto id=program.shader.id();
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);glUseProgram(id);
  glUniform2f(glGetUniformLocation(id,"surface_size"),c.surfaceWidth,c.surfaceHeight);
  glUniformMatrix3fv(glGetUniformLocation(id,"transform"),1,GL_FALSE,c.transform.m.data());
  const auto attr=static_cast<GLuint>(glGetAttribLocation(id,"point"));
  glBindBuffer(GL_ARRAY_BUFFER,0);glEnableVertexAttribArray(attr);
  auto draw=[&](const std::vector<float>& points,GLenum primitive,Color color){
    color.a*=c.opacity;glUniform4f(glGetUniformLocation(id,"color"),color.r*color.a,color.g*color.a,color.b*color.a,color.a);
    glVertexAttribPointer(attr,2,GL_FLOAT,GL_FALSE,0,points.data());glDrawArrays(primitive,0,points.size()/2);
  };
  const auto band=editorBand(config,index); const auto s=editorStyle(config,index);
  const float sx=c.width/displayWidth,sy=c.height/displayHeight;
  const bool border=s.borderWidth>0;
  // Keep thin borders and small corners visible at miniature size.
  const float borderPixels=border?std::max(1.F,s.borderWidth*sx):0;
  const auto borderColour=border?rgbHex(std::stoul(s.borderColor.substr(1,6),nullptr,16)):Color{};
  for(int i=1;i<4;++i){
    draw({c.width*i/4,0,c.width*i/4,c.height},GL_LINES,rgba(.3,.4,.5,.3));
    draw({0,c.height*i/4,c.width,c.height*i/4},GL_LINES,rgba(.3,.4,.5,.3));
  }
  auto cards=galleryLayout(static_cast<GalleryView>(index),24,12,12,displayWidth,displayHeight*band.height,s.angle,false,&s);
  std::stable_sort(cards.begin(),cards.end(),[](const auto& a,const auto& b){return a.z<b.z;});
  for(const auto& card:cards){
    std::vector<float> points;
    auto point=[&](float u,float v){auto p=card.project(u,v);points.push_back(p.x*sx);points.push_back((p.y+band.y*displayHeight)*sy);};
    if(card.globe){
      const auto mesh=cardMesh(card);
      for(std::size_t i=0;i<mesh.size();i+=5){points.push_back(mesh[i]*sx);points.push_back((mesh[i+1]+band.y*displayHeight)*sy);}
    } else if(card.shape==5){
      const float middle=(card.radialMin+card.radialMax)/2;
      const float half=(card.radialMax-card.radialMin)/2;
      const float inner=std::max(card.radialInner,card.radialGap>0?card.radialGap/(2*std::max(.01F,std::sin(half))):0.F);
      for(int j=0;j<=24;++j)for(float radius:{inner,card.radialOuter}){
        const float inset=radius>0?std::asin(std::clamp(card.radialGap/(2*radius),0.F,1.F)):0;
        const float spread=std::max(0.F,half-inset),angle=middle-spread+2*spread*j/24;
        point(.5F+std::sin(angle)*radius/card.width,.5F+(card.radialCenter-std::cos(angle)*radius)/card.height);
      }
    } else if(card.shape==2){point(.25F,0);point(.75F,0);point(1,.5F);point(.75F,1);point(.25F,1);point(0,.5F);}
    else if(card.shape==1){
      const float d=card.slope*card.height/2;
      point(.5F+(-card.sliceWidth/2-d)/card.width,0);point(.5F+(card.sliceWidth/2-d)/card.width,0);
      point(.5F+(card.sliceWidth/2+d)/card.width,1);point(.5F+(-card.sliceWidth/2+d)/card.width,1);
    }else{point(0,0);point(1,0);point(1,1);point(0,1);}
    const float shade=(card.index%5)/5.F;
    const auto fill=card.index==12?rgba(.82,.64,.43,.95):rgba(.23F+shade*.2F,.38F+shade*.15F,.52F+shade*.13F,.8);
    const auto primitive=card.globe?GL_TRIANGLES:card.shape==5?GL_TRIANGLE_STRIP:GL_TRIANGLE_FAN;
    const bool rounded=s.radius>0 && card.shape!=5 && card.shape!=2 && !card.globe;
    const auto shape=rounded?roundCorners(points,s.radius*sx):points;
    draw(shape,primitive,fill);
    if(border) {
      auto outline=shape;
      if(card.globe) {
        // Where a tile passes behind the globe, its border follows the horizon.
        outline.clear();bool visible=false;
        for(int side=0;side<4;++side)for(int step=0;step<12;++step) {
          const float t=step/12.F,u=side==0?t:side==1?1:side==2?1-t:0,v=side==0?0:side==1?t:side==2?1:1-t;
          const auto surface=card.globe->point(u,v);auto p=card.project(u,v);
          const float centre=std::hypot(surface.x,surface.y);
          if(card.globe->amount<.9999F || surface.z>=0)visible=true;
          else if(centre>.001F) {
            p.x+=card.globe->radius*surface.x*(1/centre-1);p.y+=card.globe->radius*surface.y*(1/centre-1);
          }
          outline.push_back(p.x*sx);outline.push_back((p.y+band.y*displayHeight)*sy);
        }
        if(!visible)continue;
      } else if(card.shape==5) {
        // The strip alternates between the sector's two arcs; walk out along one and back along the other.
        outline.clear();
        for(std::size_t at=0;at<points.size();at+=4)outline.insert(outline.end(),{points[at],points[at+1]});
        for(std::size_t at=points.size();at>0;at-=4)outline.insert(outline.end(),{points[at-2],points[at-1]});
      }
      const auto ring=borderRing(outline,borderPixels);
      if(!ring.empty())draw(ring,GL_TRIANGLES,borderColour);
    } else if(card.shape!=5 && !card.globe)draw(shape,GL_LINE_LOOP,rgba(.75,.83,.9,.65));
  }
  if(guides){
    const float top=band.y*c.height,bottom=(band.y+band.height)*c.height;
    const float frameTop=std::max(1.F,top),frameBottom=std::min(c.height-1,bottom);
    draw({1,frameTop,c.width-1,frameTop,c.width-1,frameBottom,1,frameBottom},GL_LINE_LOOP,rgba(.92,.77,.6,1));
    float x=c.width/2,y=(top+bottom)/2;
    if(index==7){x=c.width*s.fanX/100;y=top+(bottom-top)*s.fanY/100;}
    draw({x-9,y,x+9,y,x,y-9,x,y+9},GL_LINES,rgba(1,.9,.75,1));
    if(index==7){
      const float angle=fanDirectionDegrees(s)*3.14159265359F/180;
      const float dx=std::sin(angle),dy=-std::cos(angle);
      // Clip the aim ray to the miniature, keeping its arrowhead on screen.
      float length=std::hypot(c.width,c.height);
      if(std::abs(dx)>.0001F)length=std::min(length,((dx>0?c.width:0)-x)/dx);
      if(std::abs(dy)>.0001F)length=std::min(length,((dy>0?c.height:0)-y)/dy);
      length=std::max(0.F,length-12);
      const float tx=x+dx*length,ty=y+dy*length;
      const auto color=tool==PlacementTool::Aim?rgba(1,.9,.55,1):rgba(1,.9,.75,.8);
      draw({x,y,tx,ty},GL_LINES,color);
      if(length>12)draw({tx,ty,tx-dx*10-dy*5,ty-dy*10+dx*5,tx-dx*10+dy*5,ty-dy*10-dx*5},GL_TRIANGLES,color);
    }
    if(tool==PlacementTool::Angle){
      const float fraction=index==7?(s.fanSpread-30)/330:index==0?(s.angle+35)/70:s.angle/(index==1?75:index==5?160:45);
      draw({0,c.height-12,c.width,c.height-12},GL_LINES,rgba(1,.9,.75,1));
      for(int tick=0;tick<=4;++tick)draw({c.width*tick/4,c.height-17,c.width*tick/4,c.height-7},GL_LINES,rgba(1,.9,.75,1));
      const float marker=c.width*fraction;
      draw({marker-5,c.height-25,marker+5,c.height-25,marker,c.height-16},GL_TRIANGLES,rgba(1,.9,.75,1));
    }
    if(tool==PlacementTool::Cards || tool==PlacementTool::Ring){
      const bool sideHand=index==5 && (s.edge=="left" || s.edge=="right");
      const float rw=c.width*(tool==PlacementTool::Ring?s.ringWidth*2:sideHand?s.cardHeight:s.cardWidth)/200;
      const float rh=(bottom-top)*(tool==PlacementTool::Ring?s.ringHeight*2:sideHand?s.cardWidth:s.cardHeight)/200;
      draw({c.width/2-rw,(top+bottom)/2-rh,c.width/2+rw,(top+bottom)/2-rh,c.width/2+rw,(top+bottom)/2+rh,c.width/2-rw,(top+bottom)/2+rh},GL_LINE_LOOP,rgba(1,.9,.75,1));
    }
  }
  glDisableVertexAttribArray(attr);
}
}
