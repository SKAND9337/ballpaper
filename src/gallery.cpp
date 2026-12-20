#include "gallery.h"
#include "selection_effect.h"
#include "colour_picker.h"
#include "decoder.h"
#include "library.h"
#include "core/deferred_call.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <set>
#include <numeric>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "render/text/glyph_registry.h"
#include "core/files/resource_paths.h"
#include <pango/pangocairo.h>
namespace ballpaper {
namespace {
class GalleryProgram final:public RenderExtension {
public:
  ShaderProgram shader;
  GLuint badges=0,icons=0;
  struct Text { GLuint texture=0;float width=0,height=0; };
  std::map<std::tuple<std::string,float,float>,Text> texts;
  void dropTexts(){for(auto& [key,t]:texts)glDeleteTextures(1,&t.texture);texts.clear();}
  void destroy() override { shader.destroy();if(badges)glDeleteTextures(1,&badges);if(icons)glDeleteTextures(1,&icons);badges=icons=0;dropTexts(); }
  void abandon() noexcept override { shader.abandon();badges=icons=0;texts.clear(); }
  // Moon names and row headers, rendered at the output's pixel scale so they stay crisp.
  const Text& text(const std::string& text,float size,float scale) {
    const auto key=std::tuple{text,size,scale};
    if(auto found=texts.find(key);found!=texts.end())return found->second;
    if(texts.size()>32)dropTexts();
    GLuint label=0;
    auto* probe=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);auto* measure=cairo_create(probe);
    auto* layout=pango_cairo_create_layout(measure);
    auto* font=pango_font_description_from_string("Sans Semi-Bold");pango_font_description_set_absolute_size(font,double(size)*scale*PANGO_SCALE);
    pango_layout_set_font_description(layout,font);pango_layout_set_text(layout,text.c_str(),-1);
    int w=0,h=0;pango_layout_get_pixel_size(layout,&w,&h);
    const int padX=int(16*scale),padY=int(8*scale),width=std::min(w+2*padX,2048),height=h+2*padY;
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,width,height);auto* cr=cairo_create(surface);
    cairo_set_source_rgba(cr,1,1,1,1);cairo_move_to(cr,padX,padY);pango_cairo_update_layout(cr,layout);pango_cairo_show_layout(cr,layout);
    cairo_surface_flush(surface);
    const auto stride=cairo_image_surface_get_stride(surface)/4;
    const auto* argb=reinterpret_cast<const std::uint32_t*>(cairo_image_surface_get_data(surface));
    std::vector<unsigned char> pixels(std::size_t(width)*height*4,255);
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)pixels[(std::size_t(y)*width+x)*4+3]=argb[std::size_t(y)*stride+x]>>24;
    glGenTextures(1,&label);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,label);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    pango_font_description_free(font);g_object_unref(layout);cairo_destroy(cr);cairo_surface_destroy(surface);cairo_destroy(measure);cairo_surface_destroy(probe);
    return texts[key]={label,width/scale,height/scale};
  }
  void initialize() {
    if(shader.isValid())return;
    shader.create(R"(
precision highp float;
attribute vec3 point;
attribute vec2 texcoord;
uniform vec2 surface_size;
uniform mat3 transform;
varying vec2 uv;
void main(){
  uv=texcoord;
  vec2 screen=(transform*vec3(point.xy,1.0)).xy/surface_size;
  gl_Position=vec4(vec2(screen.x*2.0-1.0,1.0-screen.y*2.0)*point.z,0.0,point.z);
})",R"(
precision highp float;
uniform sampler2D image,badges,secondary_image,icons;
uniform vec2 secondary_size;
uniform float secondary_mix, selection_effect;
uniform vec2 image_size,card_size,canvas_size,origin,pixel_scale,surface_size;
uniform float opacity,ready,failed,chosen,hovered,video,slope,slice_width;
uniform int shape;
uniform vec4 globe_light;
uniform float globe_gap;
uniform float chrome,corner_radius,border_width,unfold,selection_mode,checked;
uniform vec2 vertical_clip;
uniform vec2 ring_size;
uniform vec3 radial_size;
uniform vec3 radial_angles;
uniform vec3 border_color;
uniform vec4 moon;
uniform vec3 moon_color;
varying vec2 uv;
vec2 photoUV(vec2 p,vec2 size){
  float ratio=(card_size.x/card_size.y)/(size.x/size.y);
  vec2 crop=ratio<1.0?vec2(ratio,1.0):vec2(1.0,1.0/ratio);
  return .5+(p-.5)*crop;
}
float hash(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}
float box(vec2 p,vec2 halfsize,float r){vec2 q=abs(p)-halfsize+r;return length(max(q,0.0))+min(max(q.x,q.y),0.0)-r;}
float segment(vec2 p,vec2 a,vec2 b){vec2 v=b-a;return length(p-a-v*clamp(dot(p-a,v)/dot(v,v),0.0,1.0));}
void main(){
  vec2 screen=vec2(gl_FragCoord.x/pixel_scale.x,surface_size.y-gl_FragCoord.y/pixel_scale.y)-origin;
  if(screen.x<0.0 || screen.x>canvas_size.x || screen.y<vertical_clip.x || screen.y>vertical_clip.y)discard;
  vec3 gold=vec3(.918,.773,.608);
  if(shape==7){
    // A moon is a small globe: same light, same lens, same gold for focus.
    vec2 p=(uv-.5)*card_size;float R=card_size.x*.5-6.0,d=length(p),aa=1.0/max(pixel_scale.x,.1);
    if(d>R+5.0)discard;
    vec2 q=p/R;float l=min(length(q),1.0),z=sqrt(max(0.0,1.0-l*l));
    float light=.42+.58*max(0.0,dot(vec3(q,z),normalize(vec3(-.35,-.45,1.0))));
    vec3 base=moon_color;
    if(moon.x>.5 && ready>.5){
      float stretch=l>.0001?asin(l)/l:1.0;
      base=texture2D(image,photoUV(.5+q*stretch/3.14159265,image_size)).rgb;
    }
    vec3 color=base*light*mix(1.0,.5,moon.z);
    if(moon.w>.5){
      // The badge fades with a tapering moon, or its minimum size would swallow the disc.
      vec2 b=p-vec2(R*.6,R*.6);float rb=max(R*.42,11.0),bd=length(b),inside=(1.0-smoothstep(rb-aa,rb,bd))*smoothstep(10.0,18.0,R);
      color=mix(color,vec3(.04,.05,.07),inside*.9);
      vec2 cell=.5+b/rb*.62;
      float ink=texture2D(icons,vec2((moon.w-1.0+clamp(cell.x,0.0,1.0))/3.0,clamp(cell.y,0.0,1.0))).a;
      color=mix(color,gold,ink*inside);
    }
    float disc=clamp(.5-(d-R)/aa,0.0,1.0);
    float rim=hovered>.5?(1.0-smoothstep(1.5,3.0,R-d))*disc:0.0;
    color=mix(color,gold,rim*.9);
    float ring=moon.y*clamp(.5-(abs(d-(R+3.0))-1.1)/aa,0.0,1.0);
    float a=max(disc,ring);
    vec3 c=mix(color,gold,ring*(1.0-disc));
    gl_FragColor=vec4(c*a,a)*opacity;return;
  }
  if(shape==8){
    // Moon names and row headers: a pill with the text baked into the image texture.
    vec2 p=(uv-.5)*card_size;float aa=1.0/max(pixel_scale.x,.1);
    float pill=clamp(.5-box(p,card_size*.5,card_size.y*.5)/aa,0.0,1.0);
    float ink=texture2D(image,uv).a;
    // The pill must stand off a pure black backdrop as well as the globe, so it is lifted slate with a faint rim.
    float rim=clamp(.5-(abs(box(p,card_size*.5,card_size.y*.5))-.75)/aa,0.0,1.0);
    vec3 c=mix(mix(vec3(.13,.14,.17),vec3(.32,.33,.37),rim),vec3(.96,.96,.94),ink);
    float a=pill;
    gl_FragColor=vec4(c*a,a)*opacity;return;
  }
  if(shape==3){
    vec2 cell=floor(uv*canvas_size/2.5);
    vec2 at=(cell+.5)*2.5/canvas_size;
    float ring=length((at-.5)/ring_size);
    float dust=exp(-pow((ring-1.0)*9.0,2.0));
    float random=hash(cell);
    float speck=step(.58,random)*(1.0-smoothstep(.05,.50,length(fract(uv*canvas_size/2.5)-.5)));
    float a=dust*speck*(.16+.34*random)*opacity;
    gl_FragColor=vec4(mix(gold,vec3(.48,.66,.78),random)*a,a);return;
  }
  vec2 p=(uv-.5)*card_size;
  float distance=box(p,card_size*.5,min(corner_radius,min(card_size.x,card_size.y)*.5));
  if(shape==1){
    float normal=sqrt(1.0+slope*slope);
    vec2 q=vec2((abs(p.x-slope*p.y)-slice_width*.5)/normal,abs(p.y)-card_size.y*.5)+6.0;
    distance=length(max(q,0.0))+min(max(q.x,q.y),0.0)-6.0;
  }
  if(shape==2)distance=max(abs(p.y)-card_size.y*.5,(abs(p.x)+abs(p.y)*card_size.x/(2.0*card_size.y)-card_size.x*.5)/1.1547);
  float aa=1.0/max(pixel_scale.x,.1);
  if(shape==5){
    vec2 q=vec2(p.x,radial_size.z-p.y);
    float r=length(q),angle=r>.00001?atan(q.x,q.y):0.0;
    float middle=(radial_angles.x+radial_angles.y)*.5,halfspan=(radial_angles.y-radial_angles.x)*.5;
    float side=r*sin(clamp(abs(angle-middle)-halfspan,-1.57079632679,1.57079632679));
    // Tiny coverage overlap prevents antialiasing from exposing a hairline seam.
    side+=radial_angles.z>0.0?radial_angles.z*.5:-aa*.75;
    distance=max(max(radial_size.x-r,r-radial_size.y),side);
  }
  distance=mix(distance,box(p,card_size*.5,0.0),unfold);
  float coverage=clamp(.5-distance/aa,0.0,1.0);
  if(shape==6)coverage=1.0;
  float shadow=(shape==5 || shape==6)?0.0:exp(-max(distance,0.0)/5.0)*.32;
  if(distance>18.0)discard;
  vec3 color=vec3(.13,.16,.20)+.025*step(.5,fract((p.x+p.y)/24.0));
  vec4 source=vec4(color,1.0);
  if(ready>.5){
    source=texture2D(image,photoUV(uv,image_size));
    if(secondary_mix>0.0){
      source=mix(source,texture2D(secondary_image,photoUV(uv,secondary_size)),secondary_mix);
    }
    color=mix(vec3(.06,.07,.09),source.rgb,source.a);
  }
  color*=1.0-chrome*.28*smoothstep(.65,1.0,uv.y);
  float border=1.0-smoothstep(chosen>.5?2.5:1.0,chosen>.5?3.5:2.0,-distance);
  color=mix(color,failed>.5?vec3(.84,.36,.34):chosen>.5?gold:vec3(.60,.64,.70),border*(chosen>.5?.95:.45));
  if(chrome<.5){
    color=ready>.5?source.rgb*mix(1.0,source.a,unfold):color;
  }
  float rim=border_width>0.0?1.0-smoothstep(border_width,border_width+aa,-distance):0.0;
  color=mix(color,border_color,rim*(1.0-unfold));
  if(chrome<.5 && shape==5 && hovered>.5)color=mix(color,gold,(1.0-smoothstep(1.0,2.0,-distance))*.85*(1.0-unfold));
  // Type badge, selection mark and video play indicator live inside the card mask.
  vec2 pixel=uv*card_size;
  if(chrome>.5 && card_size.x>100.0 && card_size.y>70.0){
    vec2 badge=pixel-vec2(card_size.x*.5-30.0,12.0);
    if(badge.x>=0.0 && badge.x<60.0 && badge.y>=0.0 && badge.y<20.0){
      color=mix(color,vec3(.04,.05,.07),.78);
      color=mix(color,vec3(.94,.94,.92),texture2D(badges,vec2(badge.x/60.0,(badge.y+video*20.0)/40.0)).a);
    }
    if(chosen>.5 && selection_mode<.5){
      vec2 mark=pixel-vec2(card_size.x*.5,46.0);
      float circle=1.0-smoothstep(8.0,9.0,length(mark));color=mix(color,gold,circle);
      float tick=min(segment(mark,vec2(-4.0,0.0),vec2(-1.0,3.0)),segment(mark,vec2(-1.0,3.0),vec2(4.0,-3.0)));
      color=mix(color,vec3(.08,.10,.12),(1.0-smoothstep(.7,1.6,tick))*circle);
    }
    if(hovered>.5 && ready>.5){
      vec2 sw=pixel-vec2(card_size.x*.5-40.0,card_size.y-20.0);
      float slot=floor(sw.x/16.0);float dot=length(vec2(mod(sw.x,16.0)-8.0,sw.y));
      if(slot>=0.0 && slot<5.0 && dot<6.0)color=mix(vec3(.96),texture2D(image,vec2(.12+slot*.19,.5)).rgb,step(dot,4.7));
    }
  }
  if(selection_mode>.5 && chrome>.5){
    vec2 mark=pixel-vec2(25.0,25.0);
    float square=1.0-smoothstep(-.5,.5,box(mark,vec2(11.0),3.0));
    float inset=1.0-smoothstep(-.5,.5,box(mark,vec2(9.0),2.0));
    color=mix(color,vec3(.94),square);
    color=mix(color,checked>.5?gold:vec3(.08,.10,.12),inset);
    float tick=min(segment(mark,vec2(-5.0,0.0),vec2(-1.0,4.0)),segment(mark,vec2(-1.0,4.0),vec2(6.0,-4.0)));
    if(checked>.5)color=mix(color,vec3(.08,.10,.12),(1.0-smoothstep(.8,1.8,tick))*square);
  }
  if(chrome>.5 && video>.5){
    vec2 q=(uv-.5)*card_size;
    float circle=1.0-smoothstep(20.0,21.0,length(q));color=mix(color,vec3(.03,.04,.06),circle*.65);
    float play=step(-5.0,q.x)*step(q.x,9.0)*step(abs(q.y),(.9-q.x/14.0)*9.0);
    color=mix(color,vec3(.97),play*circle);
  }
  if(chrome>.5 && failed>.5){vec2 q=(uv-.5)*card_size;float cross=min(segment(q,vec2(-10,-10),vec2(10,10)),segment(q,vec2(-10,10),vec2(10,-10)));color=mix(color,vec3(.9,.4,.35),1.0-smoothstep(1.0,2.0,cross));}
  if(shape==6){
    vec2 q=(screen-globe_light.xy)/max(globe_light.z,1.0);
    float z=sqrt(max(0.0,1.0-dot(q,q)));
    float light=.42+.58*max(0.0,dot(vec3(q,z),normalize(vec3(-.35,-.45,1.0))));
    color*=mix(1.0,light,globe_light.w);
    float seam=1.0-smoothstep(globe_gap*.5,globe_gap*.5+aa,-distance);
    color=mix(color,vec3(.025,.035,.05),seam*.8*globe_light.w);
    if(chosen>.5 || hovered>.5)color=mix(color,gold,(1.0-smoothstep(2.0,3.5,-distance))*globe_light.w);
  }
  float a=coverage+(1.0-coverage)*shadow;
  if(selection_effect>.5)gl_FragColor=source*coverage*opacity;
  else gl_FragColor=vec4(color*coverage,a)*opacity;
})");
    // Render the tiny badge atlas once with the same native font stack as the UI.
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,120,80);
    auto* cr=cairo_create(surface);cairo_set_source_rgba(cr,1,1,1,1);
    auto* layout=pango_cairo_create_layout(cr);
    auto* font=pango_font_description_from_string("Sans Bold");pango_font_description_set_absolute_size(font,20*PANGO_SCALE);
    pango_layout_set_font_description(layout,font);
    for(int i=0;i<2;++i){
      pango_layout_set_text(layout,i?"VIDEO":"PHOTO",-1);int w,h;pango_layout_get_pixel_size(layout,&w,&h);
      cairo_move_to(cr,(120-w)/2.F,i*40+(40-h)/2.F);pango_cairo_show_layout(cr,layout);
    }
    cairo_surface_flush(surface);
    std::array<unsigned char,120*80*4> pixels{};
    const auto* argb=reinterpret_cast<const std::uint32_t*>(cairo_image_surface_get_data(surface));
    for(std::size_t i=0;i<120*80;++i){pixels[i*4]=pixels[i*4+1]=pixels[i*4+2]=255;pixels[i*4+3]=argb[i]>>24;}
    glGenTextures(1,&badges);glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,badges);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,120,80,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glActiveTexture(GL_TEXTURE0);pango_font_description_free(font);g_object_unref(layout);cairo_destroy(cr);cairo_surface_destroy(surface);
    createIcons();
  }
  // Tag-moon badges use the same Tabler glyphs as the rest of the UI: tag, folder, photo series.
  void createIcons() {
    constexpr int cell=96;
    static FT_Library library=nullptr;
    if(!library && FT_Init_FreeType(&library)!=0){library=nullptr;return;}
    FT_Face face=nullptr;
    if(FT_New_Face(library,paths::libraryAssetPath("fonts/noctalia-tabler.ttf").c_str(),0,&face)!=0)return;
    auto* fontFace=cairo_ft_font_face_create_for_ft_face(face,0);
    static cairo_user_data_key_t owner;
    cairo_font_face_set_user_data(fontFace,&owner,face,[](void* f){FT_Done_Face(static_cast<FT_Face>(f));});
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,cell*3,cell);auto* cr=cairo_create(surface);
    cairo_set_font_face(cr,fontFace);cairo_set_font_size(cr,cell*.8);cairo_set_source_rgba(cr,1,1,1,1);
    const char* names[]={"tag","folder","library-photo"};
    for(int i=0;i<3;++i) {
      cairo_glyph_t glyph{FT_Get_Char_Index(face,GlyphRegistry::lookup(names[i])),0,0};cairo_text_extents_t extents;
      cairo_glyph_extents(cr,&glyph,1,&extents);
      glyph.x=i*cell+(cell-extents.width)/2-extents.x_bearing;glyph.y=(cell-extents.height)/2-extents.y_bearing;
      cairo_show_glyphs(cr,&glyph,1);
    }
    cairo_surface_flush(surface);
    const auto stride=cairo_image_surface_get_stride(surface)/4;
    const auto* argb=reinterpret_cast<const std::uint32_t*>(cairo_image_surface_get_data(surface));
    std::vector<unsigned char> pixels(std::size_t(cell)*3*cell*4,255);
    for(int y=0;y<cell;++y)for(int x=0;x<cell*3;++x)pixels[(std::size_t(y)*cell*3+x)*4+3]=argb[std::size_t(y)*stride+x]>>24;
    glGenTextures(1,&icons);glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,icons);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,cell*3,cell,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glActiveTexture(GL_TEXTURE0);
    cairo_destroy(cr);cairo_surface_destroy(surface);cairo_font_face_destroy(fontFace);
  }
};
}
Gallery::~Gallery(){stopFacets();release();}
void Gallery::release(){
  for(auto& [i,a]:assets){a->subscription.disconnect();cache.release(a->request);}assets.clear();
  for(auto& [i,a]:fallback)cache.release(a->request);fallback.clear();
  for(auto& [i,a]:base){a->subscription.disconnect();cache.release(a->request);}base.clear();
  for(auto& [i,a]:faces){a->subscription.disconnect();cache.release(a->request);}faces.clear();
  baseOrder.clear();baseNext=basePending=0;
}
ImageDecodeRequest Gallery::request(std::size_t index,int size)const{
  const auto& item=items[index];
  ImageDecodeRequest result{.path=(item.preview.empty() || fs::exists(item.path))?item.path:item.preview,.targetSize=size,.mipmap=true};
  result.generation=cache.generation(result.path);
  return result;
}
// A small copy of every wallpaper decodes in the background, so tiles draw at once wherever the view moves.
void Gallery::prefetchBase(){
  if(basePumping || items.empty() || !globe())return;
  basePumping=true;
  if(baseOrder.empty() && base.empty()) {
    baseOrder.resize(items.size());std::iota(baseOrder.begin(),baseOrder.end(),std::size_t{0});
    std::vector<float> distance(items.size());
    if(globe()) {
      const GlobeGrid grid(items.size());
      for(std::size_t i=0;i<items.size();++i) {
        const auto c=grid.centre(i);
        const float dx=std::abs(c.x-globePan.x),dy=std::abs(c.y-globePan.y);
        distance[i]=std::hypot(std::min(dx,grid.columns-dx),std::min(dy,grid.rows-dy));
      }
    } else for(std::size_t i=0;i<items.size();++i)distance[i]=std::abs(float(i)-float(selected));
    std::stable_sort(baseOrder.begin(),baseOrder.end(),[&](auto a,auto b){return distance[a]<distance[b];});
  }
  // A short queue keeps visible decodes from waiting behind the backfill.
  while(basePending<8 && baseNext<baseOrder.size()) {
    const auto i=baseOrder[baseNext++];
    if(base.contains(i))continue;
    auto a=std::make_unique<Asset>();auto* stable=a.get();
    a->request=request(i,64);
    if(a->request.path.starts_with("https://"))continue;
    cache.acquire(a->request);++basePending;base.emplace(i,std::move(a));
    stable->subscription=cache.subscribeReady(stable->request,[this,stable](TextureHandle t){
      stable->texture=t;stable->failed=!t.valid();--basePending;if(changed)changed();prefetchBase();
    });
  }
  basePumping=false;
  // Grouping reads the small thumbnails the base layer just cached, so it never doubles the decode work.
  if(globe() && !facetsStarted && baseNext>=baseOrder.size() && !basePending)startFacets();
}
const Gallery::Asset* Gallery::shown(std::size_t index)const{
  const auto current=assets.find(index);
  if(current!=assets.end() && (current->second->texture.valid()))return current->second.get();
  if(const auto old=fallback.find(index);old!=fallback.end())return old->second.get();
  if(const auto small=base.find(index);small!=base.end() && small->second->texture.valid())return small->second.get();
  return current==assets.end()?nullptr:current->second.get();
}
void Gallery::setItems(std::vector<Item> value){stopFacets();release();items=std::move(value);facets.reset();facetSelection={};visible.clear();moonArcs={};hoveredMoon.reset();moonDragArc.reset();facetsStarted=false;selected=0;target=0;motion={};gridMotion={};gridTarget=0;hovered.reset();globePan={};globeZoom=1;globeDragging=false;prepare();}
void Gallery::focus(std::size_t index) {
  if(index>=items.size() || index==selected)return;
  selected=index;if(changed)changed();
}
std::size_t Gallery::navigationTarget(int step) const {
  if(items.empty())return 0;
  const auto count=static_cast<long long>(items.size());
  const auto base=view==GalleryView::Fan && !preview?target:static_cast<long long>(selected);
  return ((base+step)%count+count)%count;
}
void Gallery::select(std::size_t index,bool animate){
  if(index>=items.size())return;
  selected=index;target=static_cast<long long>(index);
  if(globe()) {
    motion={static_cast<double>(target),0};
    globePan=GlobeGrid(globeCount()).centre(globePosition(index));
    prepare();if(changed)changed();return;
  }
  if(animate && view!=GalleryView::Wall && view!=GalleryView::Hex) {
    const auto count=static_cast<long long>(items.size());
    target+=static_cast<long long>(std::round((motion.position-target)/count))*count;
  }
  if(!animate || view==GalleryView::Wall || view==GalleryView::Hex)motion={static_cast<double>(target),0};
  if(grid())ensureSelectionVisible(animate);
  prepare();if(changed)changed();
}
double Gallery::maxScroll() const {return items.empty()?0:std::max(0,static_cast<int>((items.size()+columns()-1)/columns())-capacity()/columns());}
void Gallery::ensureSelectionVisible(bool animate) {
  const int row=selected/columns(),rows=capacity()/columns();
  if(row<gridTarget)gridTarget=row;
  else if(row>=gridTarget+rows)gridTarget=row-rows+1;
  gridTarget=std::clamp(gridTarget,0.0,maxScroll());
  if(!animate)gridMotion={gridTarget,0};
}
std::size_t Gallery::scroll(int rows) {
  if(!grid() || items.empty() || rows==0)return selected;
  const double old=gridTarget;
  if((gridTarget-gridMotion.position)*rows<0){gridTarget=gridMotion.position;gridMotion.velocity=0;}
  gridTarget=std::clamp(gridTarget+rows,std::max(0.0,gridMotion.position-3),std::min(maxScroll(),gridMotion.position+3));
  const auto moved=static_cast<long long>(std::round(gridTarget)-std::round(old));
  selected=std::clamp(static_cast<long long>(selected)+moved*columns(),0LL,static_cast<long long>(items.size())-1);
  target=selected;motion={static_cast<double>(selected),0};
  prepare();if(changed)changed();return selected;
}
std::size_t Gallery::browseWheel(int direction) {
  if(!direction || items.empty())return selected;
  if(globe())return rotateGlobe(direction*.13F,0);
  if(grid())return scroll(direction);
  if(motion.velocity*direction<0)motion.velocity=0;
  select(repeatTarget(direction>0?1:-1));
  return selected;
}
void Gallery::setView(GalleryView value){view=value;motion={static_cast<double>(selected),0};target=selected;gridTarget=0;gridMotion={};if(grid())ensureSelectionVisible(false);hovered.reset();globePan={};globeZoom=1;globeDragging=false;globeArrows=0;prepare();}
void Gallery::setSize(float w,float h,float a,float pixelScale){width=w;height=h;angle=a;scale=pixelScale;if(grid()){
  if(layoutColumns!=columns() || layoutRows!=capacity()/columns()) {
    layoutColumns=columns();layoutRows=capacity()/columns();ensureSelectionVisible(false);
  }
  gridTarget=std::clamp(gridTarget,0.0,maxScroll());gridMotion.position=std::clamp(gridMotion.position,0.0,maxScroll());}prepare();}
bool Gallery::advance(float dt){if(!moving())return false;if(grid())gridMotion.advance(gridTarget,dt);else motion.advance(target,dt);prepare();return true;}
// Held arrows combine, so two at once roll the globe diagonally.
std::size_t Gallery::globeArrow(int x,int y,bool pressed) {
  const int bit=x<0?1:x>0?2:y<0?4:8;
  globeArrows=pressed?globeArrows|bit:globeArrows&~bit;
  if(!pressed || !globe() || items.empty())return selected;
  const int sx=((globeArrows&2)?1:0)-((globeArrows&1)?1:0),sy=((globeArrows&8)?1:0)-((globeArrows&4)?1:0);
  const float step=sx && sy?.09F/std::sqrt(2.F):.09F;
  return rotateGlobe(-sx*step,-sy*step);
}
std::size_t Gallery::rotateGlobe(float horizontal,float vertical) {
  if(!globe() || items.empty())return selected;
  // Angles are surface travel at the centre, so the grid follows the pointer.
  const GlobeGrid grid(globeCount());
  globePan=grid.wrap({globePan.x-horizontal/grid.cellAngle,globePan.y-vertical/grid.cellAngle});
  const auto cards=layout();
  if(!cards.empty())selected=cards.back().index;
  hovered.reset();prepare();if(changed)changed();return selected;
}
std::size_t Gallery::zoomGlobe(int steps) {
  if(!globe() || items.empty() || !steps)return selected;
  globeZoom=std::clamp(globeZoom*std::pow(1.25F,float(steps)),1.F,4.F);
  hovered.reset();prepare();if(changed)changed();return selected;
}
float Gallery::globeRadius() const {return std::max(1.F,std::min(width,height)*globeFraction()*globeZoom);}
bool Gallery::beginGlobeDrag(float x,float y) {
  if(!globe() || std::hypot(x-width/2,y-height/2)>globeSphereRadius())return false;
  globeDragging=true;globeDragged=false;globeStartX=globeLastX=x;globeStartY=globeLastY=y;return true;
}
std::size_t Gallery::dragGlobe(float x,float y) {
  if(!globeDragging)return selected;
  if(!globeDragged && std::hypot(x-globeStartX,y-globeStartY)<5)return selected;
  globeDragged=true;
  const auto result=rotateGlobe((x-globeLastX)/globeRadius(),(y-globeLastY)/globeRadius());
  globeLastX=x;globeLastY=y;return result;
}
std::optional<std::size_t> Gallery::endGlobeDrag(float x,float y) {
  if(!globeDragging)return {};
  dragGlobe(x,y);globeDragging=false;
  return globeDragged?std::nullopt:hit(x,y);
}
std::vector<GalleryCard> Gallery::layout()const{
  auto cards=galleryLayout(view,globe()?globeCount():items.size(),selected,motion.position,width,height,angle,preview,style?&*style:nullptr,grid()&&!preview?gridMotion.position:-1,displayAspect,globePan,globeZoom,globeFraction(),globeMagnifies());
  if(globe() && !visible.empty())for(auto& card:cards)card.index=visible[card.index];
  if((preview || (items.size()==1 && view!=GalleryView::Fan && view!=GalleryView::Globe)) && !cards.empty()) {
    const Asset* found=shown(selected);
    if(found && found->texture.valid()) {
      const auto& t=found->texture;const float ratio=static_cast<float>(t.width)/t.height;
      cards[0].width=std::min(width*.94F,height*.94F*ratio);cards[0].height=cards[0].width/ratio;
    }
  } else if(!layer && view==GalleryView::Collection && !cards.empty() && height>16) {
    float top=height/2,bottom=height/2;
    for(const auto& card:cards)for(float u:{0.F,1.F})for(float v:{0.F,1.F}){
      const float y=card.project(u,v).y;
      top=std::min(top,y);bottom=std::max(bottom,y);
    }
    // Fit tilted corners inside the Library without changing the saved style.
    const float halfExtent=std::max(height/2-top,bottom-height/2);
    if(halfExtent>height/2-8){
      const float fit=(height/2-8)/halfExtent;
      for(auto& card:cards){
        card.y=height/2+(card.y-height/2)*fit;
        card.width*=fit;card.height*=fit;
      }
    }
  }
  return cards;
}
bool Gallery::ready()const{
  if(items.empty())return false;
  for(const auto& card:layout()) {
    if(grid() && (card.y+card.height/2<=0 || card.y-card.height/2>=height))continue;
    const Asset* found=shown(card.index);
    if(!found || (!found->texture.valid() && !found->failed))return false;
    if(card.secondaryIndex && card.secondaryMix>0) {
      const Asset* other=shown(*card.secondaryIndex);
      if(!other || (!other->texture.valid() && !other->failed))return false;
    }
  }
  return true;
}
void Gallery::prepare(){
  if(width<=1 || height<=1 || items.empty())return;
  if(preparing){prepareAgain=true;return;}
  preparing=true;
  do {
    prepareAgain=false;
    std::set<std::size_t> needed;
    std::vector<std::size_t> priority;
    auto need=[&](std::size_t i){if(needed.insert(i).second)priority.push_back(i);};
    const auto cards=layout();
    std::map<std::size_t,int> sizes;
    for(const auto& card:cards) {
      const auto* displayed=shown(card.index);
      const auto texture=displayed?displayed->texture:TextureHandle{};
      int size;
      if(globe()) {
        const float cell=globeRadius()*GlobeGrid(globeCount()).cellAngle*scale;
        size=cell<=64?64:galleryThumbnailSize(cell,cell,1);
      } else size=galleryThumbnailSize(card.width,card.height,scale,texture.sourceWidth,texture.sourceHeight,preview?4096:1024);
      sizes[card.index]=std::max(sizes[card.index],size);
      if(card.secondaryIndex)sizes[*card.secondaryIndex]=std::max(sizes[*card.secondaryIndex],size);
    }
    // Visible cards first; speculative rows must never delay the viewport.
    if(globe()) {
      // Layout is back-to-front for painting; load the readable centre first.
      for(auto c=cards.rbegin();c!=cards.rend();++c)need(c->index);
    } else for(const auto& c:cards)if(!grid() || (c.y+c.height/2>0 && c.y-c.height/2<height))need(c.index);
    if(selected<items.size())need(selected);
    for(const auto& c:cards)need(c.index);
    for(const auto& c:cards)if(c.secondaryIndex)need(*c.secondaryIndex);
    // Moon faces span more pixels than a tile, so they decode at their own larger size.
    std::set<std::size_t> faceNeeded;
    if(moonsShown())for(const auto& moon:moons())if(facets->groups[moon.id].family!=FacetFamily::Colour)faceNeeded.insert(facets->groups[moon.id].face);
    for(auto i:faceNeeded)if(!faces.contains(i)) {
      auto a=std::make_unique<Asset>();auto* stable=a.get();a->request=request(i,256);
      cache.acquire(a->request);faces.emplace(i,std::move(a));
      stable->subscription=cache.subscribeReady(stable->request,[this,stable](TextureHandle t){stable->texture=t;stable->failed=!t.valid();if(changed)changed();});
    }
    std::erase_if(faces,[&](auto& entry){if(faceNeeded.contains(entry.first))return false;entry.second->subscription.disconnect();cache.release(entry.second->request);return true;});
    if(grid() && !preview) {
      const int cols=columns(),rows=capacity()/cols;
      const int first=std::max(0,static_cast<int>(std::floor(std::min(gridMotion.position,gridTarget)))-2)*cols;
      const int last=std::min(static_cast<int>(items.size()),(static_cast<int>(std::ceil(std::max(gridMotion.position,gridTarget)))+rows+2)*cols);
      for(int i=first;i<last;++i)need(i);
    }
    for(auto i:priority) {
      const int wanted=sizes.contains(i)?sizes[i]:256;
      if(const auto current=assets.find(i);current!=assets.end()) {
        auto& previous=current->second;
        if(previous->failed || previous->request.targetSize==wanted || !previous->texture.valid())continue;
        previous->subscription.disconnect();
        if(const auto old=fallback.find(i);old!=fallback.end())cache.release(old->second->request);
        fallback[i]=std::move(previous);assets.erase(current);
      }
      auto a=std::make_unique<Asset>();auto* stable=a.get();
      // Start with the shared small tier. A larger request keeps that texture on
      // screen until it is ready; small cards never pay for the larger decode.
      a->request=request(i,fallback.contains(i)?wanted:std::min(wanted,256));
      cache.acquire(a->request);assets.emplace(i,std::move(a));
      stable->subscription=cache.subscribeReady(stable->request,[this,stable](TextureHandle t){
        stable->texture=t;stable->failed=!t.valid();if(changed)changed();prepare();
      });
    }
    std::erase_if(assets,[&](auto& entry){if(needed.contains(entry.first))return false;entry.second->subscription.disconnect();cache.release(entry.second->request);return true;});
    std::erase_if(fallback,[&](auto& entry){
      const auto current=assets.find(entry.first);
      if(needed.contains(entry.first) && current!=assets.end() && !current->second->texture.valid())return false;
      cache.release(entry.second->request);return true;
    });
    cache.trimUnused(grid() || globe()?48:8);
    // Only the globe needs a library-wide tiny atlas for its tiles and facets.
    if(globe())prefetchBase();
  }while(prepareAgain);
  preparing=false;
}
std::size_t Gallery::globePosition(std::size_t index) const {
  if(visible.empty())return index;
  const auto at=std::ranges::lower_bound(visible,index);
  return at==visible.end()?0:std::size_t(at-visible.begin());
}
void Gallery::stopFacets() {
  if(facetsAlive)*facetsAlive=false;
  if(facetWorker.joinable())facetWorker.join();
}
// Signatures and groups build off the main thread; the result lands on the next main loop turn.
void Gallery::startFacets() {
  facetsStarted=true;stopFacets();
  facetsAlive=std::make_shared<std::atomic_bool>(true);
  auto alive=facetsAlive;auto snapshot=items;
  facetWorker=std::jthread([this,alive,snapshot=std::move(snapshot)]{
    try {
      RasterDecoder decoder;
      FacetPixels pixels=[&](const Item& item)->std::optional<std::tuple<std::vector<std::uint8_t>,int,int>> {
        const auto path=(item.preview.empty() || fs::exists(item.path))?item.path:item.preview;
        if(path.starts_with("https://"))return std::nullopt;
        auto image=decoder.loadFile(path,64,false);
        if(!image)return std::nullopt;
        return std::tuple{std::move(image->rgba),image->width,image->height};
      };
      const auto signatures=facetSignatures(snapshot,pixels,alive.get());
      if(!*alive)return;
      // The library root is the deepest folder holding every item, so folder tags name real subfolders.
      fs::path root;
      for(const auto& item:snapshot) {
        const auto parent=fs::path(item.path).parent_path();
        if(root.empty()){root=parent;continue;}
        while(!root.empty() && root!=root.root_path() && parent.lexically_relative(root).native().starts_with(".."))root=root.parent_path();
      }
      Json annotations=Json::object();
      try{annotations=loadLibraryAnnotations();}catch(const std::exception&){}
      auto index=std::make_shared<const FacetIndex>(buildFacets(snapshot,root,signatures,annotations));
      if(!*alive)return;
      DeferredCall::callLater([this,alive,index]{
        if(!*alive)return;
        facets=index;refreshMoons();prepare();if(changed)changed();
      });
    }catch(const std::exception& e){std::cerr<<"ballpaper: Filter moons unavailable: "<<e.what()<<'\n';}
  });
}
void Gallery::refreshMoons() {
  if(!facets)return;
  // Colour on top, tags on the left, look-alike groups on the right.
  constexpr std::array<FacetFamily,3> families{FacetFamily::Colour,FacetFamily::Tag,FacetFamily::Content};
  for(int arc=0;arc<3;++arc) {
    auto& input=moonArcs[arc];input.ids.clear();input.counts.clear();
    for(auto id:facets->family(families[arc])) {
      const auto count=facets->count(id,facetSelection);
      if(count){input.ids.push_back(id);input.counts.push_back(count);}
    }
    input.scroll=std::clamp(input.scroll,0.F,moonScrollLimit(input,width,height,moonRing(),arc));
  }
}
std::vector<Moon> Gallery::moons() const {
  if(!moonsShown())return {};
  return moonLayout(moonArcs,width,height,moonRing());
}
std::optional<std::size_t> Gallery::moonAt(float x,float y) const {
  for(const auto& moon:moons())if(moon.alpha>.3F && std::hypot(x-moon.x,y-moon.y)<=moon.radius+2)return moon.id;
  return {};
}
bool Gallery::overMoonArc(float x,float y) const {
  return moonsShown() && moonArcAt(x,y,width,height,moonRing()).has_value();
}
void Gallery::applyMoons() {
  visible=facetSelection.empty()?std::vector<std::size_t>{}:facets->visible(facetSelection);
  if(!visible.empty() && !std::ranges::binary_search(visible,selected))selected=visible.front();
  target=static_cast<long long>(selected);
  globePan=GlobeGrid(globeCount()).centre(globePosition(selected));
  hovered.reset();refreshMoons();prepare();if(changed)changed();
}
std::size_t Gallery::toggleMoon(std::size_t group) {
  if(!facets || group>=facets->groups.size())return selected;
  auto& slot=facetSelection.of(facets->groups[group].family);
  if(slot==group)slot.reset();else slot=group;
  applyMoons();return selected;
}
std::size_t Gallery::clearMoons() {
  if(!facets || facetSelection.empty())return selected;
  facetSelection={};applyMoons();return selected;
}
bool Gallery::scrollMoonArc(float x,float y,float delta) {
  if(!moonsShown())return false;
  const float r=moonRing();
  const auto arc=moonArcAt(x,y,width,height,r);if(!arc)return false;
  auto& input=moonArcs[*arc];
  input.scroll=std::clamp(input.scroll+delta,0.F,moonScrollLimit(input,width,height,r,*arc));
  prepare();if(changed)changed();return true;
}
bool Gallery::beginMoonDrag(float x,float y) {
  if(!moonsShown())return false;
  moonDragArc=moonArcAt(x,y,width,height,moonRing());
  if(!moonDragArc)return false;
  moonDragLast=*moonDragArc==0?x:y;return true;
}
// Dragging along an arc slides its moons with the pointer, like a carousel.
bool Gallery::dragMoons(float x,float y) {
  if(!moonDragArc)return false;
  const float r=moonRing();
  const float now=*moonDragArc==0?x:y,delta=moonDragLast-now;moonDragLast=now;
  auto& input=moonArcs[*moonDragArc];
  input.scroll=std::clamp(input.scroll+delta,0.F,moonScrollLimit(input,width,height,r,*moonDragArc));
  prepare();if(changed)changed();return true;
}
std::optional<std::size_t> Gallery::hit(float x,float y)const{
  if(x<0 || x>=width || ((!allowOverflow || grid()) && (y<0 || y>=height)))return {};
  if(globe() && std::hypot(x-width/2,y-height/2)>globeSphereRadius())return {};
  auto cards=layout();for(auto i=cards.rbegin();i!=cards.rend();++i)if(i->alpha>.05F && i->hit(x,y)) {
    if(i->secondaryIndex) {
      const Asset* primary=shown(i->index);const Asset* other=shown(*i->secondaryIndex);
      if((!primary || !primary->texture.valid()) && other && other->texture.valid())return *i->secondaryIndex;
    }
    return i->index;
  }return {};
}
std::pair<float,float> Gallery::verticalBounds() const {
  float top=0,bottom=height;
  if(allowOverflow && !grid())for(const auto& card:layout()) {
    if(card.alpha<=.05F)continue;
    for(float u:{0.F,1.F})for(float v:{0.F,1.F}) {
      const auto point=card.project(u,v);
      top=std::min(top,point.y);bottom=std::max(bottom,point.y);
    }
  }
  return {top,bottom};
}
std::size_t Gallery::repeatTarget(int step)const{
  if(globe())return navigationTarget(step);
  if(items.empty())return 0;
  auto base=static_cast<long long>(std::round(motion.position));
  if(grid()) {
    auto first=static_cast<long long>(std::round(gridMotion.position))*columns();
    base=std::clamp(static_cast<long long>(selected),first,first+capacity()-1);
  }
  auto count=static_cast<long long>(items.size());
  return static_cast<std::size_t>(((base+step)%count+count)%count);
}
std::size_t Gallery::stopRepeating(){if(globe())return selected;if(grid()) {
  gridTarget=std::clamp(static_cast<double>(gridMotion.stopRepeating()),0.0,maxScroll());
  const int cols=columns(),first=static_cast<int>(gridTarget)*cols;
  selected=std::clamp(static_cast<int>(selected),first,std::min(static_cast<int>(items.size())-1,first+capacity()-1));
  target=selected;motion={static_cast<double>(selected),0};return selected;
}target=motion.stopRepeating();auto count=static_cast<long long>(items.size());selected=count?((target%count+count)%count):0;return selected;}
bool Gallery::beginDeparture(float top,float screenHeight,TextureHandle texture) {
  auto cards=layout();
  auto chosen=std::find_if(cards.rbegin(),cards.rend(),[this](const auto& c){return c.index==selected;});
  if(chosen==cards.rend()) {
    // Fan hit testing can select the visible fallback of an unreadable sector.
    chosen=std::find_if(cards.rbegin(),cards.rend(),[this](const auto& c){
      const Asset* primary=shown(c.index);
      return c.secondaryIndex==selected && (!primary || !primary->texture.valid());
    });
    if(chosen!=cards.rend()){chosen->index=selected;chosen->secondaryIndex.reset();chosen->secondaryMix=0;}
  }
  if(chosen==cards.rend())return false;
  departureSelection=cards.rend()-chosen-1;
  for(auto& card:cards)card.y+=top;
  departureCards=std::move(cards);departureTop=top;departureHeight=screenHeight;
  departureProgress=expansionProgress=0;departureTexture=texture;
  return true;
}
void Gallery::setDepartureProgress(float progress,float expansion){departureProgress=progress;expansionProgress=expansion<0?progress:expansion;if(changed)changed();}
void Gallery::cancelDeparture(){departureCards.clear();departureTexture={};if(changed)changed();}
void Gallery::draw(RenderBackend& backend,const CustomDrawContext& c)const{
  const bool departing=!departureCards.empty();
  const auto settings=style?*style:defaultLayoutStyle(view);
  const auto expansion=settings.expansionEffect=="default"?std::string(defaultMotion(view)):settings.expansionEffect;
  GalleryCard selectedCard;
  TextureHandle processed;
  if(departing) {
    selectedCard=departingCard(departureCards[departureSelection],departureMotion(expansion,view),true,expansionProgress,width,departureHeight);
    if(expansion=="slat-turn") {
      const auto slats=slatExpansionTexture(backend,processed.valid()?processed:departureTexture,expansionProgress,selectedCard.width,selectedCard.height,c.pixelScaleX,settings.slatPageTurns);
      if(slats.valid())processed=slats;
    }
  }
  auto& program=backend.extension<GalleryProgram>();program.initialize();auto id=program.shader.id();
  auto loc=[id](const char* name){return glGetUniformLocation(id,name);};
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);glUseProgram(id);
  glUniform2f(loc("surface_size"),c.surfaceWidth,c.surfaceHeight);glUniform2f(loc("canvas_size"),width,height);
  const float opening=expansionProgress*expansionProgress*(3-2*expansionProgress);
  if(allowOverflow && !grid())
    glUniform2f(loc("vertical_clip"),-c.transform.m[7],c.surfaceHeight-c.transform.m[7]);
  else glUniform2f(loc("vertical_clip"),departing?departureTop*(1-opening):0,
    departing?std::lerp(departureTop+height,departureHeight,opening):height);
  glUniform2f(loc("pixel_scale"),c.pixelScaleX,c.pixelScaleY);glUniform2f(loc("origin"),c.transform.m[6],c.transform.m[7]);
  glUniformMatrix3fv(loc("transform"),1,GL_FALSE,c.transform.m.data());
  glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,program.badges);glUniform1i(loc("badges"),1);
  glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,program.icons);glUniform1i(loc("icons"),3);
  glActiveTexture(GL_TEXTURE0);glUniform1i(loc("image"),0);
  glUniform1i(loc("secondary_image"),2);
  glUniform1f(loc("chrome"),!layer);
  glUniform1f(loc("selection_mode"),selectionMode);
  glUniform2f(loc("ring_size"),settings.ringWidth/200,settings.ringHeight/200);
  glUniform1f(loc("border_width"),style?style->borderWidth:0);
  const auto border=style?std::stoul(resolvedBorderColour(style->borderColor,style->borderThemeRole).substr(1),nullptr,16):0xffffff;
  glUniform3f(loc("border_color"),((border>>16)&255)/255.F,((border>>8)&255)/255.F,(border&255)/255.F);
  auto draw=[&](const GalleryCard& card,bool particles,bool chosenDeparture=false){
    const Asset* a=shown(card.index);
    const Asset* b=card.secondaryIndex?shown(*card.secondaryIndex):nullptr;
    if((!a || !a->texture.valid()) && b && b->texture.valid())a=b;
    const bool blend=!chosenDeparture && a && a!=b && a->texture.valid() && b && b->texture.valid();
    glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,blend?b->texture.id.value():0);
    glUniform2f(loc("secondary_size"),blend?b->texture.width:1,blend?b->texture.height:1);
    glUniform1f(loc("secondary_mix"),blend?card.secondaryMix:0);
    glActiveTexture(GL_TEXTURE0);
    const auto imageTexture=chosenDeparture?(processed.valid()?processed:departureTexture):a?a->texture:TextureHandle{};
    glUniform1f(loc("selection_effect"),chosenDeparture && processed.valid());
    bool valid=imageTexture.valid();
    glBindTexture(GL_TEXTURE_2D,valid?imageTexture.id.value():0);
    glUniform2f(loc("image_size"),valid?imageTexture.width:1,valid?imageTexture.height:1);
    glUniform1f(loc("unfold"),card.unfold);
    glUniform4f(loc("globe_light"),card.globe?card.x-card.globe->centerX:0,card.globe?card.y-card.globe->centerY:0,
      card.globe?card.globe->radius:1,card.globe?card.globe->amount:0);
    glUniform1f(loc("globe_gap"),settings.gap);
    glUniform1f(loc("checked"),card.index<items.size() && checked.contains(items[card.index].path));
    glUniform1f(loc("corner_radius"),card.radius);glUniform2f(loc("card_size"),card.width,card.height);glUniform1f(loc("ready"),valid);
    glUniform1f(loc("failed"),a && a->failed);glUniform1f(loc("chosen"),card.index==selected);
    glUniform1f(loc("hovered"),hovered && *hovered==card.index);glUniform1f(loc("video"),!particles && card.index<items.size() && isVideo(items[card.index].path));
    glUniform1f(loc("slope"),card.slope);glUniform1f(loc("slice_width"),card.sliceWidth);
    glUniform3f(loc("radial_size"),card.radialInner,card.radialOuter,card.radialCenter);
    glUniform3f(loc("radial_angles"),card.radialMin,card.radialMax,card.radialGap);
    glUniform1i(loc("shape"),particles?3:card.shape);glUniform1f(loc("opacity"),card.alpha*c.opacity);
    float pad=particles?0:.08F;
    const auto vertices=cardMesh(card,chosenDeparture && expansion=="slat-turn"?0:pad,std::max(c.pixelScaleX,c.pixelScaleY));
    auto point=static_cast<GLuint>(glGetAttribLocation(id,"point")),texture=static_cast<GLuint>(glGetAttribLocation(id,"texcoord"));
    glBindBuffer(GL_ARRAY_BUFFER,0);glVertexAttribPointer(point,3,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data());glVertexAttribPointer(texture,2,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data()+3);
    glEnableVertexAttribArray(point);glEnableVertexAttribArray(texture);glDrawArrays(GL_TRIANGLES,0,vertices.size()/5);glDisableVertexAttribArray(point);glDisableVertexAttribArray(texture);
  };
  if(view==GalleryView::Sandy && !preview) {
    GalleryCard dust{0,width/2,height/2+(departing?departureTop:0),width,height};
    dust.alpha=departing?1-std::min(1.F,departureProgress*3):1;draw(dust,true);
  }
  if(departing) {
    for(std::size_t i=0;i<departureCards.size();++i)if(i!=departureSelection)
      draw(departingEffectCard(departureCards[i],settings.departureEffect,view,departureProgress,width,departureHeight),false);
    draw(selectedCard,false,true);
  } else for(const auto& card:layout())draw(card,false);
  if(departing || !moonsShown())return;
  auto submit=[&](const GalleryCard& card){
    const auto vertices=cardMesh(card,0,std::max(c.pixelScaleX,c.pixelScaleY));
    auto point=static_cast<GLuint>(glGetAttribLocation(id,"point")),texture=static_cast<GLuint>(glGetAttribLocation(id,"texcoord"));
    glBindBuffer(GL_ARRAY_BUFFER,0);glVertexAttribPointer(point,3,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data());glVertexAttribPointer(texture,2,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data()+3);
    glEnableVertexAttribArray(point);glEnableVertexAttribArray(texture);glDrawArrays(GL_TRIANGLES,0,vertices.size()/5);glDisableVertexAttribArray(point);glDisableVertexAttribArray(texture);
  };
  glUniform1f(loc("secondary_mix"),0);glUniform1f(loc("unfold"),0);
  std::optional<Moon> labelled;
  for(const auto& m:moons()) {
    const auto& group=facets->groups[m.id];const bool picture=group.family!=FacetFamily::Colour;
    const auto sharp=faces.find(group.face);
    const Asset* a=!picture?nullptr:sharp!=faces.end() && sharp->second->texture.valid()?sharp->second.get():shown(group.face);
    const bool valid=a && a->texture.valid();
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,valid?a->texture.id.value():0);
    glUniform2f(loc("image_size"),valid?a->texture.width:1,valid?a->texture.height:1);glUniform1f(loc("ready"),valid);
    const auto& chosen=facetSelection.of(group.family);
    const float badge=group.family!=FacetFamily::Tag?0:group.kind==TagKind::Folder?2:group.kind==TagKind::Series?3:1;
    glUniform4f(loc("moon"),picture,chosen==m.id,chosen && chosen!=m.id,badge);
    // Neutral moons get a fixed shade, or a dark group would vanish against the backdrop.
    std::array<float,3> tint{group.colour[0]/255.F,group.colour[1]/255.F,group.colour[2]/255.F};
    const float high=std::max({tint[0],tint[1],tint[2]}),low=std::min({tint[0],tint[1],tint[2]}),mean=(tint[0]+tint[1]+tint[2])/3;
    if(high-low<.1F)tint.fill(mean<.15F?.17F:mean<.45F?.45F:.85F);
    else for(auto& v:tint)v=std::clamp(mean/high*.8F+(v/high*.8F-mean/high*.8F)*1.25F,0.F,1.F);
    glUniform3f(loc("moon_color"),tint[0],tint[1],tint[2]);
    glUniform1f(loc("hovered"),hoveredMoon==m.id);glUniform1i(loc("shape"),7);glUniform1f(loc("opacity"),m.alpha*c.opacity);
    GalleryCard card;card.x=m.x;card.y=m.y;card.width=card.height=2*(m.radius+6);card.radius=0;glUniform2f(loc("card_size"),card.width,card.height);
    submit(card);
    if(hoveredMoon==m.id && group.family==FacetFamily::Tag)labelled=m;
  }
  const float scale=std::max(c.pixelScaleX,c.pixelScaleY);
  auto drawText=[&](const std::string& value,float size,float x,float y,float anchor) {
    const auto& t=program.text(value,size,scale);
    GalleryCard card;card.width=t.width;card.height=t.height;card.radius=0;
    card.x=std::clamp(x-anchor*t.width,t.width/2+8,std::max(t.width/2+8,width-t.width/2-8));card.y=std::max(y,t.height/2+4);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,t.texture);
    glUniform1i(loc("shape"),8);glUniform1f(loc("opacity"),c.opacity);glUniform2f(loc("card_size"),card.width,card.height);
    submit(card);
  };
  // Each row names itself just outside its middle; the tag header steps aside while a tag name shows.
  static const std::array<std::string,3> headers{"Colours","Tags","Content"};
  for(int arc=0;arc<3;++arc) {
    if(moonArcs[arc].ids.empty() || (arc==1 && labelled))continue;
    const auto g=moonArc(arc,width,height,moonRing());const float edge=g.orbit+g.maxRadius+14;
    if(arc==0)drawText(headers[0],18,g.centreX,g.centreY-edge-6,0);
    else drawText(headers[arc],18,arc==1?g.centreX-edge:g.centreX+edge,g.centreY,arc==1?.5F:-.5F);
  }
  if(labelled) {
    const auto& t=program.text(facets->groups[labelled->id].name,20,scale);
    drawText(facets->groups[labelled->id].name,20,std::max(t.width/2+8,labelled->x-labelled->radius-12-t.width/2),labelled->y,0);
  }
}
}
