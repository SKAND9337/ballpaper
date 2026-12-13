#include "wallpaper_actions.h"
#include "wallhaven_storage.h"
#include "buckets.h"
#include "library.h"
#include <algorithm>
namespace ballpaper {
std::vector<CurrentWallpaper> currentWallpapers(const Json& status) {
  if(!status.value("ok",false))throw std::runtime_error(status.value("error","Cannot read current wallpapers"));
  std::vector<CurrentWallpaper> result;
  for(const auto& row:status.at("outputs")) {
    const auto assignment=row.value("current",Json());
    if(!row.value("running",true) || !assignment.is_object() || assignment.value("path","").empty())continue;
    CurrentWallpaper current;
    current.output=row.at("name");current.item.path=assignment.at("path");
    current.item.name=fs::path(current.item.path).stem().string();
    current.bucket=assignment.value("bucket",row.value("bucket",std::string("all")));
    const auto workspace=row.value("workspace",Json());
    if(workspace.is_object())current.workspace=workspace.value("name","");
    try{current.item=restoreWallhavenItem(current.item);}
    catch(const std::exception& e){current.item.metadata["source_error"]=e.what();}
    result.push_back(std::move(current));
  }
  std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.output<b.output;});
  return result;
}
std::vector<CurrentWallpaper> selectCurrentWallpapers(const Json& status,const std::string& output,bool saving) {
  auto items=currentWallpapers(status);
  if(!output.empty() && output!="*")
    std::erase_if(items,[&](const auto& item){return item.output!=output;});
  if(saving && items.empty())throw std::runtime_error("No current wallpaper on the selected display");
  if(saving && output.empty() && items.size()>1)
    throw std::runtime_error("Several displays have wallpapers. Specify an OUTPUT, or '*' for all displays.");
  if(!saving && !output.empty() && output!="*" && items.empty())
    throw std::runtime_error("No current wallpaper on that display");
  return items;
}
Json currentWallpaperJson(const CurrentWallpaper& current) {
  const auto& item=current.item;
  return {{"output",current.output},{"bucket",current.bucket},{"workspace",current.workspace},
    {"path",item.path},{"name",item.name},{"url",item.url},{"source",item.source},{"artist",item.artist},{"metadata",item.metadata}};
}
fs::path keepWallpaper(const Item& original,const std::string& bucket,bool favorite,
                       const fs::path& library,const std::atomic_bool* alive) {
  if(alive && !*alive)throw std::runtime_error("Cancelled");
  auto item=restoreWallhavenItem(original);auto path=fs::path(item.path);
  if(isCachedWallhaven(path) || !fs::is_regular_file(path)) {
    if(item.metadata.value("provider","")!="Wallhaven")throw std::runtime_error("Wallpaper file is no longer available");
    const auto config=loadBuckets();
    path=saveWallhavenItem(item,wallhavenDownloadDirectory(config,bucket,loadWallhavenSettings(),library),alive);
    if(bucket!="all" && config.at("buckets").contains(bucket))
      changeBuckets({{"action","add"},{"bucket",bucket},{"paths",Json::array({path.string()})}});
  }
  if(favorite)editLibraryAnnotation(path,{{"favorite",true}});
  return path;
}
}
