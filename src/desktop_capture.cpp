#include "desktop_capture.h"
#include "screencopy-client.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace ballpaper {
struct DesktopCapture::Frame {
  DesktopCapture& owner;
  std::string output;
  int transform=0;
  zwlr_screencopy_frame_v1* frame=nullptr;
  wl_buffer* buffer=nullptr;
  void* mapping=MAP_FAILED;
  std::size_t bytes=0;
  unsigned width=0,height=0,stride=0;
  bool bgra=true,yInvert=false;
  std::shared_ptr<DesktopSnapshot> snapshot;
  explicit Frame(DesktopCapture& owner):owner(owner) {}
  ~Frame(){clear();}
  void clear() {
    if(frame)zwlr_screencopy_frame_v1_destroy(frame);
    if(buffer)wl_buffer_destroy(buffer);
    if(mapping!=MAP_FAILED)munmap(mapping,bytes);
    frame=nullptr;buffer=nullptr;mapping=MAP_FAILED;
  }
  void finish(bool success) noexcept {
    try {
      if(success && mapping!=MAP_FAILED) {
        auto image=std::make_shared<DesktopSnapshot>();
        image->width=width;image->height=height;image->transform=transform;
        image->bgra=bgra;image->yInvert=yInvert;
        image->pixels.resize(std::size_t(width)*height*4);
        for(unsigned y=0;y<height;++y)
          std::memcpy(image->pixels.data()+std::size_t(y)*width*4,
            static_cast<unsigned char*>(mapping)+std::size_t(y)*stride,width*4);
        snapshot=std::move(image);
      }
    }catch(const std::exception& e){std::cerr<<"ballpaper: Desktop capture: "<<e.what()<<'\n';}
    clear();
    if(owner.changed)owner.changed();
  }
  void allocate(unsigned format,unsigned w,unsigned h,unsigned row) noexcept {
    // v1 guarantees a SHM offer. Unsupported formats fail locally, without
    // sending an invalid buffer and disconnecting the application's display.
    const bool supported=format==WL_SHM_FORMAT_ARGB8888 || format==WL_SHM_FORMAT_XRGB8888
      || format==WL_SHM_FORMAT_ABGR8888 || format==WL_SHM_FORMAT_XBGR8888;
    const std::uint64_t size=std::uint64_t(row)*h;
    if(buffer || !supported || !w || !h || w>16384 || h>16384 || row<std::uint64_t(w)*4
      || size>128*1024*1024 || owner.allocated+size>256*1024*1024) {finish(false);return;}
    width=w;height=h;stride=row;bytes=size;
    bgra=format==WL_SHM_FORMAT_ARGB8888 || format==WL_SHM_FORMAT_XRGB8888;
    int fd=memfd_create("ballpaper-desktop-frost",MFD_CLOEXEC);
    if(fd<0){finish(false);return;}
    if(ftruncate(fd,bytes)<0){close(fd);finish(false);return;}
    mapping=mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(mapping==MAP_FAILED){close(fd);finish(false);return;}
    auto* pool=wl_shm_create_pool(owner.connection.shm(),fd,static_cast<int>(bytes));close(fd);
    if(!pool){finish(false);return;}
    buffer=wl_shm_pool_create_buffer(pool,0,width,height,stride,format);wl_shm_pool_destroy(pool);
    if(!buffer){finish(false);return;}
    owner.allocated+=bytes;
    zwlr_screencopy_frame_v1_copy(frame,buffer);
  }
};
DesktopCapture::DesktopCapture(WaylandConnection& connection):connection(connection) {}
DesktopCapture::~DesktopCapture()=default;
void DesktopCapture::onGlobal(wl_registry* registry,std::uint32_t name,std::string_view interface,std::uint32_t) {
  if(interface!="zwlr_screencopy_manager_v1" || manager)return;
  global=name;
  // Bind v1: a single SHM buffer offer and immediate one-shot copy, no DMA-BUF negotiation.
  manager=static_cast<zwlr_screencopy_manager_v1*>(wl_registry_bind(registry,name,&zwlr_screencopy_manager_v1_interface,1));
}
void DesktopCapture::onGlobalRemove(std::uint32_t name) {if(name==global)releaseGlobals();}
void DesktopCapture::releaseGlobals() {
  cancel();frames.clear();changed={};
  if(manager)zwlr_screencopy_manager_v1_destroy(manager);
  manager=nullptr;global=0;
}
void DesktopCapture::start(const std::string& output) {
  cancel();frames.clear();allocated=0;
  if(!manager || !connection.shm()) {
    std::cerr<<"ballpaper: Desktop frost unavailable: this desktop does not offer wlr-screencopy\n";
    return;
  }
  static const zwlr_screencopy_frame_v1_listener listener{
    .buffer=[](void* data,auto*,unsigned format,unsigned w,unsigned h,unsigned stride){static_cast<Frame*>(data)->allocate(format,w,h,stride);},
    .flags=[](void* data,auto*,unsigned flags){static_cast<Frame*>(data)->yInvert=flags&ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT;},
    .ready=[](void* data,auto*,unsigned,unsigned,unsigned){static_cast<Frame*>(data)->finish(true);},
    .failed=[](void* data,auto*){static_cast<Frame*>(data)->finish(false);},
  };
  for(const auto& info:connection.outputs()) {
    if(!output.empty() && info.connectorName!=output)continue;
    auto capture=std::make_unique<Frame>(*this);capture->output=info.connectorName;capture->transform=info.effectiveTransform();
    capture->frame=zwlr_screencopy_manager_v1_capture_output(manager,0,info.output);
    if(capture->frame)zwlr_screencopy_frame_v1_add_listener(capture->frame,&listener,capture.get());
    frames.push_back(std::move(capture));
  }
}
bool DesktopCapture::pending() const {return std::ranges::any_of(frames,[](const auto& f){return f->frame!=nullptr;});}
void DesktopCapture::cancel() {for(auto& f:frames)f->clear();}
std::shared_ptr<const DesktopSnapshot> DesktopCapture::take(const std::string& output) {
  std::shared_ptr<const DesktopSnapshot> result;
  for(const auto& frame:frames)if(frame->output==output)result=frame->snapshot;
  cancel();frames.clear();return result;
}
}
