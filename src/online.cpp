#include "online.h"
#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <mutex>
#include <unistd.h>
namespace ballpaper {
namespace {
struct Curl {
  CURL* handle;
  Curl() {
    static std::once_flag once;
    std::call_once(once, [] { if (curl_global_init(CURL_GLOBAL_DEFAULT)) throw std::runtime_error("Cannot initialise network client"); });
    handle = curl_easy_init();
    if (!handle) throw std::runtime_error("Cannot create network request");
  }
  ~Curl() { curl_easy_cleanup(handle); }
};
struct Transfer { std::string data; std::size_t limit; const std::atomic_bool* alive; };
std::string fetch(const std::string& url, std::size_t limit, const std::atomic_bool* alive) {
  Curl curl; Transfer transfer{{}, limit, alive};
  curl_easy_setopt(curl.handle, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl.handle, CURLOPT_USERAGENT, "Ballpaper/0.1 (native Wayland wallpaper browser)");
  curl_easy_setopt(curl.handle, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl.handle, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl.handle, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl.handle, CURLOPT_MAXREDIRS, 3L);
  curl_easy_setopt(curl.handle, CURLOPT_CONNECTTIMEOUT, 10L);
  curl_easy_setopt(curl.handle, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl.handle, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl.handle, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl.handle, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(limit));
  curl_easy_setopt(curl.handle, CURLOPT_WRITEDATA, &transfer);
  curl_easy_setopt(curl.handle, CURLOPT_WRITEFUNCTION, +[](char* ptr, std::size_t size, std::size_t count, void* data) -> std::size_t {
    auto& transfer = *static_cast<Transfer*>(data);
    const auto bytes = size * count;
    if (bytes > transfer.limit - transfer.data.size()) return 0;
    try { transfer.data.append(ptr, bytes); } catch (...) { return 0; }
    return bytes;
  });
  curl_easy_setopt(curl.handle, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl.handle, CURLOPT_XFERINFODATA, &transfer);
  curl_easy_setopt(curl.handle, CURLOPT_XFERINFOFUNCTION, +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
    const auto* alive = static_cast<Transfer*>(data)->alive;
    return alive && !*alive ? 1 : 0;
  });
  const auto code = curl_easy_perform(curl.handle);
  long status = 0; curl_easy_getinfo(curl.handle, CURLINFO_RESPONSE_CODE, &status);
  if (status == 429) throw std::runtime_error("Wallhaven rate limit reached; try again shortly");
  if (code) throw std::runtime_error("Wallhaven request failed: " + std::string(curl_easy_strerror(code)));
  return transfer.data;
}
bool validId(const std::string& id) {
  return id.size() == 6 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c); });
}
void save(const fs::path& path, const std::string& data) {
  fs::create_directories(path.parent_path());
  std::string temp = path.string() + ".XXXXXX";
  int fd = mkstemp(temp.data());
  if (fd < 0) throw std::runtime_error("Cannot write wallpaper download");
  std::size_t offset = 0;
  while (offset < data.size()) {
    const auto count = write(fd, data.data() + offset, data.size() - offset);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) { close(fd); unlink(temp.c_str()); throw std::runtime_error("Could not save wallpaper download"); }
    offset += count;
  }
  close(fd);
  std::error_code error; fs::rename(temp, path, error);
  if (error) { unlink(temp.c_str()); throw std::system_error(error); }
}
}
SearchResults parseWallhaven(const Json& data, const fs::path& library) {
  SearchResults result;
  result.page = data.at("meta").at("current_page"); result.lastPage = data.at("meta").at("last_page");
  for (const auto& row : data.at("data")) {
    const auto id = row.at("id").get<std::string>();
    if (!validId(id) || row.value("purity", "") != "sfw") continue;
    const auto url = row.at("path").get<std::string>();
    const auto thumb = row.at("thumbs").at("large").get<std::string>();
    const auto ext = fs::path(url).extension().string();
    if (!url.starts_with("https://w.wallhaven.cc/full/") || !thumb.starts_with("https://th.wallhaven.cc/lg/")
        || (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".webp")) continue;
    result.items.push_back({(library / "Wallhaven" / ("wallhaven-" + id + ext)).string(),
      id + " · " + row.value("resolution", ""), thumb, url, "https://wallhaven.cc/w/" + id, row.value("source", "")});
  }
  return result;
}
SearchResults searchWallhaven(const std::string& query, int page, const fs::path& library, const std::atomic_bool* alive) {
  Curl curl;
  char* escaped = curl_easy_escape(curl.handle, query.c_str(), query.size());
  if (!escaped) throw std::runtime_error("Cannot encode search query");
  const auto url = "https://wallhaven.cc/api/v1/search?purity=100&categories=111&sorting="
    + std::string(query.empty() ? "toplist" : "relevance") + "&page=" + std::to_string(std::max(1, page)) + "&q=" + escaped;
  curl_free(escaped);
  return parseWallhaven(Json::parse(fetch(url, 2 * 1024 * 1024, alive)), library);
}
fs::path wallhavenThumbnail(const std::string& url, const std::atomic_bool* alive) {
  if (!url.starts_with("https://th.wallhaven.cc/lg/")) throw std::runtime_error("Unsupported thumbnail source");
  const auto id = fs::path(url).stem().string();
  if (!validId(id)) throw std::runtime_error("Invalid thumbnail identifier");
  const auto dest = cachePath() / "wallhaven" / (id + ".jpg");
  if (!fs::exists(dest)) save(dest, fetch(url, 4 * 1024 * 1024, alive));
  return dest;
}
fs::path downloadWallhaven(const Item& item, const std::atomic_bool* alive) {
  if (item.url.empty() || fs::exists(item.path)) return item.path;
  if (!item.url.starts_with("https://w.wallhaven.cc/full/")) throw std::runtime_error("Unsupported wallpaper source");
  save(item.path, fetch(item.url, 128 * 1024 * 1024, alive));
  writeState(item.path + ".source.json", {{"provider", "Wallhaven"}, {"page", item.source}, {"artist_source", item.artist}, {"download", item.url}});
  return item.path;
}
}
