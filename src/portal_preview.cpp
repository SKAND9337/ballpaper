#include "portal_preview.h"
#include "runtime.h"
#include "render/scene/image_node.h"
#include "render/scene/rect_node.h"
#include "render/scene/text_node.h"
#include "wayland/toplevel_surface.h"
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ballpaper {
int previewPortalWallpaper(const std::string& file,const std::string& app,const std::string& target) {
  Runtime runtime;
  ToplevelSurface window(runtime.connection);
  std::unique_ptr<Node> root;
  TextureHandle texture;
  bool running=true,dirty=true,acceptFocused=false,loaded=false;
  int result=1;
  float px=0,py=0;
  window.setRenderContext(&runtime.renderer);
  auto redraw=[&]{dirty=true;window.requestRedraw();};
  auto accept=[&]{if(texture.valid()){result=0;running=false;}};
  window.setConfigureCallback([&](auto,auto){redraw();});
  window.setClosedCallback([&]{running=false;});
  window.setPrepareFrameCallback([&](bool,bool){
    if(dirty) {
      dirty=false;window.setSceneRoot(nullptr);root=std::make_unique<Node>();
      const float w=window.width(),h=window.height();root->setSize(w,h);
      auto rect=[&](float x,float y,float width,float height,Color fill){
        auto node=std::make_unique<RectNode>();node->setPosition(x,y);node->setSize(width,height);node->setStyle({.fill=fill,.radius=8});root->addChild(std::move(node));
      };
      auto text=[&](float x,float y,std::string value,float width,float size=14){
        auto node=std::make_unique<TextNode>();node->setPosition(x,y);node->setSize(width,24);node->setText(std::move(value));
        node->setColor(rgbHex(0xe8e9ee));node->setFontSize(size);node->setMaxWidth(width);node->setMaxLines(1);node->setEllipsize(TextEllipsize::End);root->addChild(std::move(node));
      };
      rect(0,0,w,h,rgbHex(0x20212a));
      text(24,38,target=="lockscreen"?"Set lock screen wallpaper?":target=="both"?"Set desktop and lock screen?":"Set desktop wallpaper?",w-48,22);
      text(24,66,app.empty()?"An application requested this wallpaper.":"Requested by "+app,w-48);
      if(texture.valid()) {
        auto node=std::make_unique<ImageNode>();node->setPosition(24,86);node->setSize(w-48,h-200);
        node->setTextureId(texture.id);node->setTextureSize(texture.width,texture.height);node->setFitMode(ImageFitMode::Contain);root->addChild(std::move(node));
      } else text(24,120,loaded?"Cannot preview this image.":"Loading preview…",w-48);
      text(24,h-84,"Applies to all displays · Fit: cover",w-48);
      rect(w-324,h-62,132,38,rgbHex(acceptFocused?0x343641:0x566080));text(w-302,h-37,"Cancel",100);
      rect(w-180,h-62,156,38,rgbHex(acceptFocused?0x566080:0x343641));text(w-166,h-37,"Set wallpaper",136);
      window.setSceneRoot(root.get());
    }
    root->layout(window.renderTarget().renderer());
  });
  runtime.connection.setPointerEventCallback([&](const PointerEvent& event){
    if(event.surface!=window.wlSurface())return;
    if(event.type==PointerEvent::Type::Enter || event.type==PointerEvent::Type::Motion){px=event.sx;py=event.sy;}
    if(event.type==PointerEvent::Type::Button && event.button==BTN_LEFT && event.pressed && py>=window.height()-62 && py<window.height()-24) {
      if(px>=window.width()-180 && px<window.width()-24)accept();
      else if(px>=window.width()-324 && px<window.width()-192)running=false;
    }
  });
  runtime.connection.setKeyboardEventCallback([&](const KeyboardEvent& event){
    if(!event.pressed)return;
    if(event.sym==XKB_KEY_Escape)running=false;
    else if(event.sym==XKB_KEY_Tab || event.sym==XKB_KEY_Left || event.sym==XKB_KEY_Right){acceptFocused=!acceptFocused;redraw();}
    else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_space){if(acceptFocused)accept();else running=false;}
  });
  if(!window.initialize(nullptr,{.width=720,.height=540,.minWidth=480,.minHeight=360,.title="Ballpaper — Set wallpaper",.appId="ballpaper.portal"}))
    throw std::runtime_error("Cannot open wallpaper preview");
  ImageDecodeRequest request{.path=file,.targetSize=1024};
  runtime.textures.acquire(request);
  auto subscription=runtime.textures.subscribeReady(request,[&](TextureHandle value){texture=value;loaded=true;redraw();});
  runtime.run([&]{return running;});
  subscription.disconnect();window.setSceneRoot(nullptr);root.reset();runtime.textures.release(request);
  return result;
}
}
