#include "library.h"
#include "settings.h"
#include "process.h"
#include "theme.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <random>
#include <set>
#include <sstream>

namespace ballpaper {
namespace {
std::string identity(const fs::path& path) { return fs::absolute(path).lexically_normal().string(); }
void shortText(const Json& value, std::size_t limit) {
  if(!value.is_string() || value.get_ref<const std::string&>().size()>limit || value.get_ref<const std::string&>().find('\0')!=std::string::npos)
    throw std::runtime_error("Invalid library text");
}
void validateAnnotation(const Json& value) {
  if(!value.is_object())throw std::runtime_error("Invalid wallpaper annotation");
  for(const auto& [key,v]:value.items()) {
    if(key=="favorite" || key=="hidden") { if(!v.is_boolean())throw std::runtime_error("Favourite and hidden must be booleans"); }
    else if(key=="tags") {
      if(!v.is_array() || v.size()>64)throw std::runtime_error("Use at most 64 tags");
      for(const auto& tag:v){shortText(tag,128);if(tag.get<std::string>().empty())throw std::runtime_error("Tags cannot be empty");}
    } else if(key=="notes")shortText(v,4096);
    else throw std::runtime_error("Unknown annotation: "+key);
  }
}
bool withinFolder(const fs::path& path,const fs::path& folder) {
  const auto relative=path.lexically_normal().lexically_relative(folder.lexically_normal());
  return !relative.empty() && *relative.begin()!="..";
}
}
Json loadLibraryAnnotations() {
  const auto file=settingsPath("library.toml");
  if(!fs::exists(file))return {{"version",1},{"items",Json::object()}};
  const auto value=readSettings(file);
  if(value.value("version",0)!=1 || !value.contains("items") || !value["items"].is_object() || value["items"].size()>100000)
    throw std::runtime_error("Invalid library annotations");
  for(const auto& [path,entry]:value["items"].items()) {
    if(!fs::path(path).is_absolute())throw std::runtime_error("Annotation paths must be absolute");
    validateAnnotation(entry);
  }
  return value;
}
Json libraryAnnotation(const Json& annotations,const fs::path& path) {
  return annotations.at("items").value(identity(path),Json::object());
}
Json editLibraryAnnotation(const fs::path& path,const Json& changes) {
  validateAnnotation(changes);
  const auto file=settingsPath("library.toml");fs::create_directories(file.parent_path());
  SessionLock lock(file.string()+".lock");if(!lock.acquired())throw std::runtime_error("Library annotations are being edited; try again");
  auto annotations=loadLibraryAnnotations();const auto key=identity(path);
  auto entry=annotations["items"].value(key,Json::object());entry.update(changes);
  if(entry.contains("tags")) {
    std::set<std::string> tags;for(const auto& tag:entry["tags"])tags.insert(lower(tag.get<std::string>()));
    entry["tags"]=tags;
  }
  annotations["items"][key]=entry;writeSettings(file,annotations);return entry;
}
void validateLibraryFilter(const Json& filter) {
  if(!filter.is_object())throw std::runtime_error("Library filter must be an object");
  for(const auto& [key,v]:filter.items()) {
    if(key=="q" || key=="folder") {shortText(v,4096);if(key=="folder" && v!="" && !fs::path(v.get<std::string>()).is_absolute())throw std::runtime_error("Filter folder must be absolute");}
    else if(key=="type") {if(v!="all" && v!="image" && v!="video")throw std::runtime_error("Type must be all, image or video");}
    else if(key=="orientation") {if(v!="all" && v!="landscape" && v!="portrait" && v!="square" && v!="ultrawide")throw std::runtime_error("Unknown orientation");}
    else if(key=="sort") {if(v!="path" && v!="name" && v!="name-desc" && v!="newest" && v!="oldest" && v!="largest" && v!="smallest" && v!="random" && v!="manual")throw std::runtime_error("Unknown library sort");}
    else if(key=="favorites" || key=="show_hidden" || key=="tags_any") {if(!v.is_boolean())throw std::runtime_error("Invalid library switch");}
    else if(key=="tags") {validateAnnotation({{"tags",v}});}
    else if(key=="colour") {if(!v.is_string() || !validHex(v.get<std::string>()))throw std::runtime_error("Colour must be #RRGGBB");}
    else if(key=="min_width" || key=="min_height" || key=="max_width" || key=="max_height" || key=="min_bytes" || key=="max_bytes" || key=="min_duration" || key=="max_duration" || key=="colour_distance") {
      if(!v.is_number() || !std::isfinite(v.get<double>()) || v.get<double>()<0 || v.get<double>()>1e15)throw std::runtime_error("Invalid numeric library filter");
      if(key=="colour_distance" && v.get<double>()>442)throw std::runtime_error("Colour distance must be 0–442");
    } else throw std::runtime_error("Unknown library filter: "+key);
  }
  for(const auto* field:{"width","height","bytes","duration"}) {
    const auto minimum=std::string("min_")+field,maximum=std::string("max_")+field;
    if(filter.contains(minimum) && filter.contains(maximum) && filter[minimum].get<double>()>filter[maximum].get<double>())throw std::runtime_error("Filter maximum is smaller than minimum");
  }
}
Json mediaFacts(const fs::path& path,bool colour,const std::atomic_bool* alive) {
  const auto key=identity(path);std::error_code ec;
  const auto size=fs::file_size(path,ec);if(ec)return Json::object();
  const auto modified=fs::last_write_time(path,ec).time_since_epoch().count();if(ec)return Json::object();
  std::uint64_t hash=14695981039346656037ULL;for(unsigned char c:key){hash^=c;hash*=1099511628211ULL;}
  const auto cache=cachePath()/"metadata"/(std::to_string(hash)+".json");Json facts=Json::object();
  try {
    if(fs::exists(cache) && fs::file_size(cache)<65536)facts=Json::parse(std::ifstream(cache));
    if(facts.value("path","")!=key || facts.value("bytes",0ULL)!=size || facts.value("mtime",0LL)!=modified)facts=Json::object();
  }catch(...){facts=Json::object();}
  if(!facts.value("probed",false)) {
    facts={{"path",key},{"bytes",size},{"mtime",modified},{"probed",true}};
    const auto result=runTool({"ffprobe","-v","error","-select_streams","v:0","-show_entries","stream=width,height:format=duration","-of","json",key},std::chrono::seconds(10),alive);
    if(result.code==0) {
      const auto info=Json::parse(result.output);
      if(info.contains("streams") && !info["streams"].empty())for(const auto* field:{"width","height"})facts[field]=info["streams"][0].value(field,0);
      try{facts["duration"]=std::stod(info.value("format",Json::object()).value("duration","0"));}catch(...){facts["duration"]=0;}
    }
  }
  if(colour && !facts.contains("colour") && !facts.value("colour_probed",false)) {
    facts["colour_probed"]=true;
    const auto result=runTool({"ffmpeg","-nostdin","-v","error","-threads","1","-i",key,"-frames:v","1","-vf","scale=1:1","-pix_fmt","rgb24","-threads","1","-f","rawvideo","pipe:1"},std::chrono::seconds(15),alive);
    if(result.code==0 && result.output.size()==3) {
      char hex[8];std::snprintf(hex,sizeof(hex),"#%02x%02x%02x",static_cast<unsigned char>(result.output[0]),static_cast<unsigned char>(result.output[1]),static_cast<unsigned char>(result.output[2]));facts["colour"]=hex;
    }
  }
  if(!alive || *alive)writeState(cache,facts);
  return facts;
}
bool matchesLibraryFilter(const Item& item,const Json& f) {
  const auto& m=item.metadata;
  if(!f.value("show_hidden",false) && m.value("hidden",false))return false;
  if(f.value("favorites",false) && !m.value("favorite",false))return false;
  const auto type=f.value("type","all");if(type!="all" && (isVideo(item.path)?"video":"image")!=type)return false;
  const auto folder=f.value("folder","");if(!folder.empty() && !withinFolder(item.path,folder))return false;
  const auto tags=m.value("tags",std::vector<std::string>{});
  const auto wanted=f.value("tags",std::vector<std::string>{});
  if(!wanted.empty()) {
    const auto has=[&](const auto& t){return std::ranges::any_of(tags,[&](const auto& v){return lower(v)==lower(t);});};
    if(f.value("tags_any",false)?!std::ranges::any_of(wanted,has):!std::ranges::all_of(wanted,has))return false;
  }
  auto haystack=lower(item.name+" "+item.path+" "+item.artist+" "+m.value("notes",""));for(const auto& tag:tags)haystack+=" "+lower(tag);
  std::istringstream terms(lower(f.value("q","")));std::string term;while(terms>>term)if(haystack.find(term)==std::string::npos)return false;
  const double w=m.value("width",0.),h=m.value("height",0.);const auto shape=f.value("orientation","all");
  if(shape!="all" && (w<=0 || h<=0))return false;
  if((shape=="landscape" && w<=h) || (shape=="portrait" && h<=w) || (shape=="square" && std::abs(w/h-1.)>.05) || (shape=="ultrawide" && w/h<2.))return false;
  for(const auto* field:{"width","height","bytes","duration"})for(const auto* bound:{"min_","max_"}) {
    const auto key=std::string(bound)+field;if(!f.contains(key))continue;
    if(!m.contains(field))return false;
    const auto actual=m[field].get<double>(),limit=f[key].get<double>();
    if(bound==std::string("min_")?actual<limit:actual>limit)return false;
  }
  if(f.contains("colour")) {
    if(!m.contains("colour") || !validHex(m["colour"].get<std::string>()))return false;
    const auto a=f["colour"].get<std::string>(),b=m["colour"].get<std::string>();double distance=0;
    for(int i=1;i<7;i+=2)distance+=std::pow(std::stoi(a.substr(i,2),nullptr,16)-std::stoi(b.substr(i,2),nullptr,16),2);
    if(std::sqrt(distance)>f.value("colour_distance",100.))return false;
  }
  return true;
}
// Size and modification time, read the same way for filters and sorting.
static void recordFileFacts(Item& item) {
  std::error_code ec;const auto size=fs::file_size(item.path,ec);if(!ec)item.metadata["bytes"]=size;
  const auto modified=fs::last_write_time(item.path,ec);if(!ec)item.metadata["mtime"]=modified.time_since_epoch().count();
}
void sortItems(std::vector<Item>& items,const std::string& order) {
  if(order=="manual" || order.empty())return;
  if(order=="random") {
    static const std::uint64_t seed=std::random_device{}()*0x9e3779b97f4a7c15ULL^std::random_device{}();
    // Hashing each path keeps the order stable when items are added, removed or rescanned.
    const auto rank=[](const std::string& path){std::uint64_t h=seed^14695981039346656037ULL;for(unsigned char c:path){h^=c;h*=1099511628211ULL;}h^=h>>33;h*=0xff51afd7ed558ccdULL;h^=h>>33;return h;};
    std::vector<std::pair<std::uint64_t,Item>> ranked;ranked.reserve(items.size());
    for(auto& item:items)ranked.emplace_back(rank(item.path),std::move(item));
    std::ranges::sort(ranked,{},&std::pair<std::uint64_t,Item>::first);
    for(std::size_t i=0;i<items.size();++i)items[i]=std::move(ranked[i].second);
    return;
  }
  const bool byTime=order=="newest" || order=="oldest",bySize=order=="largest" || order=="smallest";
  if(byTime || bySize)for(auto& item:items)if(!item.metadata.contains(byTime?"mtime":"bytes"))recordFileFacts(item);
  std::stable_sort(items.begin(),items.end(),[&](const auto& a,const auto& b){
    if(byTime || bySize) {
      const auto field=byTime?"mtime":"bytes";
      const auto x=a.metadata.value(field,0LL),y=b.metadata.value(field,0LL);
      if(x!=y)return order=="newest" || order=="largest"?x>y:x<y;
    }else if(order=="name" || order=="name-desc") {
      const auto x=lower(a.name),y=lower(b.name);if(x!=y)return order=="name"?x<y:x>y;
    }
    return a.path<b.path;
  });
}
std::string librarySortOrder() {
  try {
    const auto path=settingsPath("library-view.toml");if(!fs::exists(path))return "manual";
    const auto filters=readSettings(path);validateLibraryFilter(filters);
    return filters.value("sort",std::string("manual"));
  }catch(const std::exception&){return "manual";} // A broken Library view must not stop the picker opening.
}
Json clearedLibraryFilters(const Json& filters) {
  Json kept=Json::object();
  if(filters.is_object() && filters.contains("sort") && filters["sort"]!="manual")kept["sort"]=filters["sort"];
  return kept;
}
std::vector<Item> filterLibrary(std::vector<Item> items,const Json& filter,const std::atomic_bool* alive) {
  validateLibraryFilter(filter);const auto annotations=loadLibraryAnnotations();
  bool probe=filter.value("orientation","all")!="all" || filter.contains("colour");
  for(const auto* field:{"min_width","min_height","max_width","max_height","min_duration","max_duration"})probe|=filter.contains(field);
  for(auto& item:items) {
    if(alive && !*alive)return {};
    if(probe)item.metadata.update(mediaFacts(item.path,filter.contains("colour"),alive));
    recordFileFacts(item);
    item.metadata.update(libraryAnnotation(annotations,item.path));
  }
  std::erase_if(items,[&](const auto& item){return !matchesLibraryFilter(item,filter);});
  sortItems(items,filter.value("sort","manual"));
  return items;
}
}
