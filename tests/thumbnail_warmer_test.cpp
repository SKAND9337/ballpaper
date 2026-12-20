#include "thumbnail_warmer.h"
#include "buckets.h"
#include "decoder.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <set>
#include <unistd.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>
using namespace ballpaper;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void png(const fs::path& path,int width) {
  std::vector<std::uint8_t> rgb(std::size_t(width)*8*3,0x40);
  check(stbi_write_png(path.c_str(),width,8,3,rgb.data(),width*3),"Cannot write PNG fixture");
}
std::set<std::string> names(const std::vector<fs::path>& paths) {
  std::set<std::string> result;for(const auto& path:paths)result.insert(path.filename());return result;
}
int main() {
  char pattern[]="/tmp/ballpaper-thumbnail-warmer-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    for(const auto* variable:{"XDG_CONFIG_HOME","XDG_STATE_HOME","XDG_CACHE_HOME"})setenv(variable,(root/variable).c_str(),1);
    for(const auto* folder:{"library","display","workspace"})fs::create_directories(root/folder);
    png(root/"library/a.png",16);png(root/"library/b.png",16);
    png(root/"display/c.png",16);png(root/"workspace/d.png",16);
    std::ofstream(root/"workspace/e.mp4")<<"not decoded";
    editBuckets([&](Json& c) {
      c["directory"]=(root/"library").string();
      c["buckets"]["display"]={{"name","Display"},{"members",Json::array()},{"interval_seconds",0},{"order","shuffle"},
        {"folders",{(root/"display").string()}}};
      // a.png is also in All wallpapers: it must be listed once.
      c["buckets"]["workspace"]={{"name","Workspace"},{"members",{(root/"library/a.png").string()}},{"interval_seconds",0},
        {"order","shuffle"},{"folders",{(root/"workspace").string()}}};
      c["outputs"]={{"DP-1","display"}};
      c["workspace_wallpapers_enabled"]=true;
      c["workspaces"]={{Json::array({"name","1"}).dump(),{{"bucket","workspace"}}}};
    });
    // Outputs and workspaces add their buckets; duplicates and videos are left out.
    const auto sources=layerThumbnailSources();
    check(sources.size()==4 && names(sources)==std::set<std::string>{"a.png","b.png","c.png","d.png"},"Layer sources were wrong");
    check(std::ranges::all_of(sources,[](const auto& path){return path.is_absolute();}),"Layer sources must be local paths");

    std::atomic_bool alive=true;
    auto built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive);
    check(built.total==4 && built.done==4 && built.created==4 && !built.failed && !built.full,"Build did not create every thumbnail");
    built=buildLayerThumbnails(2,ThumbnailPriority::Foreground,{},alive);
    check(built.done==4 && !built.created,"Cached thumbnails were rebuilt");

    // A source that cannot be decoded fails once per version, and is retried after it changes.
    std::ofstream(root/"library/broken.png")<<"not an image";
    built=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive);
    check(built.total==5 && built.failed==1 && !built.created,"Broken source was not reported");
    built=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive);
    check(built.failed==1 && !built.created,"Broken source was not remembered");
    png(root/"library/broken.png",24);
    built=buildLayerThumbnails(1,ThumbnailPriority::Background,{},alive);
    check(built.created==1 && !built.failed,"Changed source was not retried");

    // Cancelling before the workers start leaves the rest undone.
    fs::remove_all(root/"XDG_CACHE_HOME");
    std::atomic_bool cancel=true;
    built=buildLayerThumbnails(1,ThumbnailPriority::Foreground,[&](const ThumbnailProgress&){cancel=false;},cancel);
    check(built.total==5 && built.done<built.total && !built.created,"Cancelled build kept going");

    // Near the budget the build stops instead of evicting what it has just made.
    built=buildLayerThumbnails(1,ThumbnailPriority::Foreground,{},alive,1024*1024+1);
    check(built.full && built.created==1 && built.done<built.total,"Full cache did not stop the build");
    check(thumbnailCacheBytes(layerThumbnailSize)>0,"Cache size was not measured");

    fs::remove_all(root);
    std::cout<<"thumbnail warmer checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
