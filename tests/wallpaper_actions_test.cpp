#include "wallpaper_actions.h"
#include "wallhaven_storage.h"
#include "buckets.h"
#include "library.h"
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
template<class F>void rejects(F f){bool rejected=false;try{f();}catch(...){rejected=true;}check(rejected,"Expected rejection");}
int main() {
  char pattern[]="/tmp/ballpaper-current-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);setenv("XDG_CACHE_HOME",(root/"cache").c_str(),1);setenv("XDG_STATE_HOME",(root/"state").c_str(),1);
    const auto library=root/"library",folder=root/"scheduled";fs::create_directories(library);fs::create_directories(folder);
    auto config=changeBuckets({{"action","create"},{"name","Scheduled"}});const auto id=bucketId(config,"Scheduled");
    changeBuckets({{"action","add-folder"},{"bucket",id},{"paths",Json::array({folder.string()})}});
    const auto cached=wallhavenCacheDirectory()/"wallhaven-abc123.jpg";
    fs::create_directories(cached.parent_path());std::ofstream(cached)<<"wallpaper";
    writeState(cached.string()+".source.json",{{"provider","Wallhaven"},{"download","https://w.wallhaven.cc/full/ab/wallhaven-abc123.jpg"},{"wallpaper",{{"id","abc123"}}},{"cache",true}});
    const auto local=library/"local.png";std::ofstream(local)<<"local";
    Json snapshot{{"ok",true},{"outputs",Json::array({
      Json{{"name","DP-1"},{"current",{{"path",cached.string()},{"bucket",id}}},{"pending",{{"path",local.string()}}},{"bucket","all"},{"workspace",{{"name","Work"}}}},
      Json{{"name","DP-2"},{"current",{{"path",local.string()}}},{"bucket","all"}},
      Json{{"name","DP-3"},{"current",{{"path",local.string()}}},{"running",false}},
      Json{{"name","DP-4"},{"current",nullptr}}})}};
    auto items=currentWallpapers(snapshot);
    check(items.size()==2 && items[0].item.path==cached && items[0].bucket==id && items[0].workspace=="Work","Displayed assignment or bucket was not captured");
    rejects([&]{selectCurrentWallpapers(snapshot,"",true);});
    rejects([&]{selectCurrentWallpapers(snapshot,"missing",true);});
    check(fs::is_empty(folder),"Ambiguous output selection saved a wallpaper");
    check(selectCurrentWallpapers(snapshot,"*",true).size()==2,"Explicit all displays did not work");
    auto selected=selectCurrentWallpapers(snapshot,"DP-1",true).front();
    // A later schedule or workspace change cannot retarget a captured action.
    snapshot["outputs"][0]["current"]["path"]=local.string();
    auto saved=keepWallpaper(selected.item,selected.bucket,true,library);
    check(saved==folder/cached.filename() && fs::exists(cached),"Favourite did not keep the captured wallpaper in its original bucket folder");
    check(libraryAnnotation(loadLibraryAnnotations(),saved).value("favorite",false),"Favourite annotation did not follow kept copy");
    check(!fs::exists(library/"Wallhaven"),"Saving used the active Library instead of the displayed bucket");
    check(loadBuckets()["buckets"][id]["members"]==Json::array({saved.string()}),"Kept wallpaper is missing from its bucket");
    check(keepWallpaper(items[1].item,"all",true,library)==local,"Local favourite was copied unnecessarily");
    check(libraryAnnotation(loadLibraryAnnotations(),local).value("favorite",false),"Local favourite failed");
    std::atomic_bool cancelled=false;rejects([&]{keepWallpaper(selected.item,id,true,library,&cancelled);});
    snapshot["outputs"]=Json::array();check(selectCurrentWallpapers(snapshot,"",false).empty(),"Empty display list failed");
    rejects([&]{selectCurrentWallpapers(snapshot,"",true);});
    fs::remove_all(root);std::cout<<"Current wallpaper actions passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
