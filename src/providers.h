#pragma once
#include "online.h"
namespace ballpaper {
using ProviderTransport=std::function<Json(const std::string&)>;
SearchResults parseBing(const Json& data,const fs::path& library,const std::string& market);
SearchResults searchBing(const fs::path& library,const std::string& market="en-GB",const std::atomic_bool* alive=nullptr,ProviderTransport transport={});
SearchResults parseYouTube(const Json& data,const fs::path& library);
SearchResults searchYouTube(const std::string& query,const fs::path& library,const std::atomic_bool* alive=nullptr);
fs::path onlineThumbnail(const std::string& url,const std::atomic_bool* alive=nullptr);
fs::path downloadOnlineItem(const Item& item,const std::atomic_bool* alive=nullptr);
Json refreshWeather(const Json& location,const std::atomic_bool* alive=nullptr,ProviderTransport transport={});
std::string weatherKind(int code,double windSpeed);
}
