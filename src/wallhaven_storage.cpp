#include "wallhaven_storage.h"
#include "wallhaven_sync.h"
#include "library.h"
#include <fstream>
#include <regex>
#include <set>
#include <unistd.h>
namespace ballpaper {
namespace {
std::string filename(const Item& item) {
  const auto id=item.metadata.value("id",std::string());
  const auto ext=fs::path(item.url).extension().string();
  if(!std::regex_match(id,std::regex("[A-Za-z0-9]{6}")) ||
     (ext!=".jpg" && ext!=".jpeg" && ext!=".png" && ext!=".webp"))
    throw std::runtime_error("Invalid Wallhaven wallpaper identity");
  return "wallhaven-"+id+ext;
}
Json metadataFile(const fs::path& path) {
  if(!fs::exists(path))return Json::object();
  if(fs::file_size(path)>1024*1024)throw std::runtime_error("Wallhaven metadata is too large");
  return Json::parse(std::ifstream(path));
}
void provenance(const Item& item,bool cache) {
  writeState(item.path+".source.json",{{"provider","Wallhaven"},{"page",item.source},
    {"artist_source",item.artist},{"download",item.url},{"wallpaper",item.metadata},{"cache",cache}});
}
}
fs::path wallhavenCacheDirectory(){return cachePath()/"wallhaven-media";}
bool isCachedWallhaven(const fs::path& path) {
  return path.is_absolute() && path.lexically_normal().parent_path()==wallhavenCacheDirectory().lexically_normal();
}
Item restoreWallhavenItem(Item item) {
  if(!item.url.empty())return item;
  const auto info=metadataFile(item.path+".source.json");
  if(info.value("provider","")!="Wallhaven") {
    if(isCachedWallhaven(item.path))throw std::runtime_error("Wallpaper cache metadata is missing");
    return item;
  }
  item.url=info.at("download");item.source=info.value("page","");item.artist=info.value("artist_source","");
  item.metadata.update(info.value("wallpaper",Json::object()));item.metadata["provider"]="Wallhaven";
  return item;
}
Item cachedWallhavenItem(Item item) {
  item=restoreWallhavenItem(std::move(item));
  item.path=(wallhavenCacheDirectory()/filename(item)).string();return item;
}
fs::path wallhavenDownloadDirectory(const Json& buckets,const std::string& bucket,
                                   const Json& settings,const fs::path& library) {
  const auto& entries=buckets.at("buckets");
  if(entries.contains(bucket)) {
    const auto& b=entries.at(bucket);
    if(!b.value("download_directory","").empty())return b.at("download_directory").get<std::string>();
    const auto folders=b.value("folders",Json::array());
    if(folders.size()==1)return folders[0].get<std::string>();
    if(folders.size()>1 && settings.value("download_directory","").empty())
      throw std::runtime_error("This bucket has several folders. Choose its download folder in Buckets.");
  }
  if(!settings.value("download_directory","").empty())return settings.at("download_directory").get<std::string>();
  return library/"Wallhaven";
}
fs::path saveWallhavenItem(Item item,const fs::path& directory,const std::atomic_bool* alive) {
  if(!directory.is_absolute())throw std::runtime_error("Download folder must be an absolute path");
  item=restoreWallhavenItem(std::move(item));
  const auto cache=cachedWallhavenItem(item);
  const auto existing=fs::path(item.path);
  item.path=(directory/filename(item)).string();
  if(fs::exists(item.path))return item.path;
  const auto from=fs::is_regular_file(existing)?existing:fs::path(cache.path);
  if(fs::is_regular_file(from)) {
    if(alive && !*alive)throw std::runtime_error("Cancelled");
    fs::create_directories(directory);
    auto temporary=(directory/".ballpaper-save-XXXXXX").string();const int fd=mkstemp(temporary.data());
    if(fd<0)throw std::runtime_error("Cannot create wallpaper download");close(fd);
    struct Temporary {fs::path path;~Temporary(){std::error_code ec;fs::remove(path,ec);}} cleanup{temporary};
    fs::copy_file(from,temporary,fs::copy_options::overwrite_existing);
    if(alive && !*alive)throw std::runtime_error("Cancelled");
    // Publish without replacing a file another process or the user created.
    if(link(temporary.c_str(),item.path.c_str())!=0) {
      if(errno==EEXIST)return item.path;
      throw std::runtime_error("Cannot publish saved wallpaper");
    }
    provenance(item,false);
    return item.path;
  }
  downloadWallhaven(cache,alive);
  return saveWallhavenItem(cache,directory,alive);
}
void pruneWallhavenCache(const Json& buckets) {
  const auto directory=wallhavenCacheDirectory();if(!fs::is_directory(directory))return;
  std::set<std::string> protectedPaths;
  std::function<void(const Json&)> collect=[&](const Json& value){
    if(value.is_string())protectedPaths.insert(value.get<std::string>());
    else if(value.is_object())for(const auto& [key,child]:value.items()){protectedPaths.insert(key);collect(child);}
    else if(value.is_array())for(const auto& child:value)collect(child);
  };
  collect(buckets);collect(readState(statePath()));collect(loadLibraryAnnotations());
  for(const auto& bucket:buckets.at("buckets"))for(const auto& source:bucket.value("wallhaven",Json::array()))
    collect(wallhavenSourceStatus(source));
  const auto cutoff=fs::file_time_type::clock::now()-std::chrono::hours(24*7);
  for(const auto& entry:fs::directory_iterator(directory)) {
    const auto path=entry.path();
    if(!std::regex_match(path.filename().string(),std::regex("wallhaven-[A-Za-z0-9]{6}\\.(jpg|jpeg|png|webp)")))continue;
    std::error_code error;
    if(entry.is_symlink(error) || !entry.is_regular_file(error))continue;
    const auto modified=entry.last_write_time(error);
    if(error || modified>=cutoff)continue;
    bool protectedFile=false;
    for(const auto& value:protectedPaths) {
      if(value==path.string() || value==directory.string()){protectedFile=true;break;}
    }
    if(protectedFile)continue;
    const auto info=metadataFile(path.string()+".source.json");
    if(info.value("provider","")!="Wallhaven" || !info.value("cache",false))continue;
    fs::remove(path);std::error_code ec;fs::remove(path.string()+".source.json",ec);
  }
}
}
