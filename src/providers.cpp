#include "providers.h"
#include "process.h"
#include "schedule.h"
#include <curl/curl.h>
#include <mutex>
#include <regex>
#include <ctime>
#include <fstream>

namespace ballpaper {
namespace {
std::string fetch(const std::string& url,std::size_t limit,const std::atomic_bool* alive) {
  static std::once_flag once;std::call_once(once,[]{if(curl_global_init(CURL_GLOBAL_DEFAULT))throw std::runtime_error("Cannot initialise network client");});
  struct Curl {CURL* handle=curl_easy_init();~Curl(){if(handle)curl_easy_cleanup(handle);}} curl;
  if(!curl.handle)throw std::runtime_error("Cannot create network request");
  struct Transfer {std::string bytes;std::size_t limit;const std::atomic_bool* alive;} transfer{{},limit,alive};
  curl_easy_setopt(curl.handle,CURLOPT_URL,url.c_str());curl_easy_setopt(curl.handle,CURLOPT_USERAGENT,"Ballpaper/0.1");
  curl_easy_setopt(curl.handle,CURLOPT_PROTOCOLS_STR,"https");curl_easy_setopt(curl.handle,CURLOPT_FOLLOWLOCATION,0L);
  curl_easy_setopt(curl.handle,CURLOPT_CONNECTTIMEOUT,10L);curl_easy_setopt(curl.handle,CURLOPT_TIMEOUT,45L);curl_easy_setopt(curl.handle,CURLOPT_NOSIGNAL,1L);
  curl_easy_setopt(curl.handle,CURLOPT_FAILONERROR,1L);curl_easy_setopt(curl.handle,CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(limit));
  curl_easy_setopt(curl.handle,CURLOPT_WRITEDATA,&transfer);
  curl_easy_setopt(curl.handle,CURLOPT_WRITEFUNCTION,+[](char* bytes,std::size_t size,std::size_t n,void* p)->std::size_t {auto& t=*static_cast<Transfer*>(p);if(size && n>t.limit/size)return 0;const auto count=size*n;if(count>t.limit-t.bytes.size())return 0;try{t.bytes.append(bytes,count);}catch(...){return 0;}return count;});
  curl_easy_setopt(curl.handle,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(curl.handle,CURLOPT_XFERINFODATA,&transfer);
  curl_easy_setopt(curl.handle,CURLOPT_XFERINFOFUNCTION,+[](void* p,curl_off_t,curl_off_t,curl_off_t,curl_off_t)->int {const auto* alive=static_cast<Transfer*>(p)->alive;return alive && !*alive;});
  const auto result=curl_easy_perform(curl.handle);long status=0;curl_easy_getinfo(curl.handle,CURLINFO_RESPONSE_CODE,&status);
  if(result || status!=200)throw std::runtime_error("Online request failed (HTTP "+std::to_string(status)+"): "+curl_easy_strerror(result));
  return transfer.bytes;
}
bool videoId(const std::string& id){return std::regex_match(id,std::regex("[A-Za-z0-9_-]{11}"));}
bool bingImage(const std::string& url){return url.starts_with("https://www.bing.com/th?id=OHR.") && url.find_first_of("\r\n\t") == std::string::npos;}
std::string idHash(const std::string& value){std::uint64_t h=14695981039346656037ULL;for(unsigned char c:value){h^=c;h*=1099511628211ULL;}return std::to_string(h);}
}
SearchResults parseBing(const Json& data,const fs::path& library,const std::string& market) {
  SearchResults result;
  for(const auto& row:data.at("images")) {
    const auto date=row.value("startdate","");const auto base=row.value("urlbase","");
    if(!std::regex_match(date,std::regex("[0-9]{8}")) || !base.starts_with("/th?id=OHR.") || base.find_first_of("&\r\n\t")!=std::string::npos)continue;
    const auto url="https://www.bing.com"+base+"_UHD.jpg";
    Item item{(library/"Bing"/(market+"-"+date+"-"+idHash(base)+".jpg")).string(),row.value("title",date),"https://www.bing.com"+base+"_640x360.jpg",url,row.value("copyrightlink",std::string{}),row.value("copyright",std::string{})};
    item.metadata={{"provider","Bing"},{"date",date},{"market",market},{"copyright",item.artist}};result.items.push_back(std::move(item));
  }
  result.total=result.items.size();return result;
}
SearchResults searchBing(const fs::path& library,const std::string& market,const std::atomic_bool* alive,ProviderTransport transport) {
  if(!std::regex_match(market,std::regex("[a-z]{2}-[A-Z]{2}")))throw std::runtime_error("Use a Bing market such as en-GB, en-US or de-DE");
  const auto url="https://www.bing.com/HPImageArchive.aspx?format=js&idx=0&n=8&mkt="+market;
  return parseBing(transport?transport(url):Json::parse(fetch(url,2*1024*1024,alive)),library,market);
}
SearchResults parseYouTube(const Json& data,const fs::path& library) {
  SearchResults result;
  const auto rows=data.contains("entries")?data["entries"]:Json::array({data});
  if(!rows.is_array())throw std::runtime_error("Invalid video search response");
  for(const auto& row:rows) {
    if(!row.is_object() || !row.value("id",Json()).is_string())continue;
    const auto id=row["id"].get<std::string>();if(!videoId(id))continue;
    if(row.value("live_status",Json()).is_string() && row["live_status"]=="is_live")continue;
    Item item{(library/"YouTube"/(id+".mkv")).string(),row.value("title",Json()).is_string()?row["title"].get<std::string>():id,"https://i.ytimg.com/vi/"+id+"/hqdefault.jpg","https://www.youtube.com/watch?v="+id,"https://www.youtube.com/watch?v="+id,row.value("channel",Json()).is_string()?row["channel"].get<std::string>():""};
    item.metadata={{"provider","YouTube"},{"id",id}};
    if(row.value("duration",Json()).is_number())item.metadata["duration"]=row["duration"];
    result.items.push_back(std::move(item));if(result.items.size()==24)break;
  }
  result.total=result.items.size();return result;
}
SearchResults searchYouTube(const std::string& query,const fs::path& library,const std::atomic_bool* alive) {
  if(query.empty() || query.size()>512)throw std::runtime_error("Enter a video search or YouTube URL (up to 512 characters)");
  const bool link=query.starts_with("https://www.youtube.com/watch?") || query.starts_with("https://youtu.be/");
  const auto result=runTool({"yt-dlp","--ignore-config","--no-playlist","--flat-playlist","--dump-single-json","--skip-download","--socket-timeout","10","--retries","1","--extractor-retries","1","--",link?query:"ytsearch24:"+query},std::chrono::seconds(45),alive);
  if(result.code==127)throw std::runtime_error("YouTube needs yt-dlp. Use the current Ballpaper package or development shell, which includes it.");
  if(result.code)throw std::runtime_error("YouTube search failed: "+result.error.substr(0,600));
  return parseYouTube(Json::parse(result.output),library);
}
fs::path onlineThumbnail(const std::string& url,const std::atomic_bool* alive) {
  if(url.starts_with("https://th.wallhaven.cc/lg/"))return wallhavenThumbnail(url,alive);
  if(!bingImage(url) && !std::regex_match(url,std::regex("https://i\\.ytimg\\.com/vi/[A-Za-z0-9_-]{11}/hqdefault\\.jpg")))throw std::runtime_error("Unsupported thumbnail source");
  const auto path=cachePath()/"online-thumbnails"/(idHash(url)+".jpg");
  if(!fs::exists(path))writeFileAtomic(path,fetch(url,8*1024*1024,alive));return path;
}
fs::path downloadOnlineItem(const Item& item,const std::atomic_bool* alive) {
  if(item.url.empty() || fs::exists(item.path))return item.path;
  const auto provider=item.metadata.value("provider","");
  if(provider=="Bing") {
    if(!bingImage(item.url))throw std::runtime_error("Unsupported Bing image URL");
    writeFileAtomic(item.path,fetch(item.url,64*1024*1024,alive));
  }else if(provider=="YouTube") {
    const auto id=item.metadata.at("id").get<std::string>();if(!videoId(id))throw std::runtime_error("Invalid YouTube video ID");
    const int height=item.metadata.value("max_height",1080);
    if(height!=720 && height!=1080 && height!=2160)throw std::runtime_error("Choose a YouTube resolution of 720p, 1080p or 4K");
    const auto limit="[height<="+std::to_string(height)+"]";
    const fs::path destination=item.path;fs::create_directories(destination.parent_path());
    // Private staging keeps partial downloads out of the library and prevents helper
    // templates from interpreting a user's folder name. Only the verified result moves.
    auto pattern=(destination.parent_path()/".ballpaper-video-XXXXXX").string();if(!mkdtemp(pattern.data()))throw std::runtime_error("Cannot stage video download");
    struct Stage {fs::path path;~Stage(){std::error_code ec;fs::remove_all(path,ec);}} stage{pattern};
    const auto result=runTool({"yt-dlp","--ignore-config","--no-playlist","--no-progress","--max-filesize","512M","--socket-timeout","15","--retries","2","-f","bestvideo"+limit+"+bestaudio/best"+limit,"--merge-output-format","mkv","--remux-video","mkv","-o",(stage.path/"video.%(ext)s").string(),"--","https://www.youtube.com/watch?v="+id},std::chrono::minutes(15),alive);
    const auto file=stage.path/"video.mkv";
    if(result.code || !fs::is_regular_file(file) || fs::file_size(file)>512*1024*1024)throw std::runtime_error("YouTube download failed: "+result.error.substr(0,240));
    if(alive && !*alive)throw std::runtime_error("Cancelled");fs::rename(file,destination);
  }else return downloadWallhaven(item,alive);
  writeState(item.path+".source.json",{{"provider",provider},{"page",item.source},{"artist",item.artist},{"metadata",item.metadata}});return item.path;
}
std::string weatherKind(int code,double wind) {
  if(code==95 || code==96 || code==99)return "stormy";
  if(code==71 || code==73 || code==75 || code==77 || code==85 || code==86)return "snowy";
  if((code>=51 && code<=67) || (code>=80 && code<=82))return "rainy";
  if(code==45 || code==48)return "foggy";
  if(wind>=40)return "windy";
  if(code==0 || code==1)return "clear";
  if(code==2 || code==3)return "cloudy";
  return {};
}
Json refreshWeather(const Json& location,const std::atomic_bool* alive,ProviderTransport transport) {
  auto config=defaultSchedules();config["location"]=location;validateSchedules(config);
  const auto url="https://api.open-meteo.com/v1/forecast?latitude="+std::to_string(location.at("latitude").get<double>())+"&longitude="+std::to_string(location.at("longitude").get<double>())+"&current=weather_code,wind_speed_10m";
  const auto data=transport?transport(url):Json::parse(fetch(url,1024*1024,alive));const auto& current=data.at("current");
  const auto weather=weatherKind(current.at("weather_code"),current.value("wind_speed_10m",0.));
  if(weather.empty())throw std::runtime_error("Unknown weather condition returned by Open-Meteo");
  Json result{{"location",location},{"updated_at",std::time(nullptr)},{"weather",weather},{"provider","Open-Meteo"}};
  writeState(cachePath()/"weather.json",result);return result;
}
}
