#include "online_sources.h"
#include "online.h"
#include "wallhaven_sync.h"
#include "wallhaven_storage.h"
#include "wallhaven_keyring.h"
#include "settings.h"
#include "buckets.h"
#include <fstream>
#include <iostream>
#include <sys/stat.h>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
template<class F> void rejects(F run){bool rejected=false;try{run();}catch(...){rejected=true;}require(rejected,"Invalid input accepted");}
Json wallpaper(const std::string& id,const std::string& purity="sfw") {
  return {{"id",id},{"purity",purity},{"resolution","1920x1080"},{"path","https://w.wallhaven.cc/full/ab/wallhaven-"+id+".jpg"},
    {"thumbs",{{"large","https://th.wallhaven.cc/lg/ab/"+id+".jpg"}}},{"source","https://example.com/artist"},{"colors",{"#000000"}}};
}
Json listing(Json rows,int page=1,int pages=1){return {{"data",rows},{"meta",{{"current_page",page},{"last_page",pages},{"total",2},{"seed","abc123"}}}};}
int main(int argc,char** argv) {
  std::string temp=(fs::temp_directory_path()/"ballpaper-wallhaven-XXXXXX").string();if(!mkdtemp(temp.data()))return 1;
  setenv("XDG_CONFIG_HOME",(temp+"/config").c_str(),1);setenv("XDG_STATE_HOME",(temp+"/state").c_str(),1);setenv("XDG_CACHE_HOME",(temp+"/cache").c_str(),1);
  int result=0;
  try {
    const auto library=fs::path(temp)/"library";fs::create_directories(library);
    auto settings=loadWallhavenSettings();auto filters=defaultWallhavenSearch();filters["q"]="+nature -city @artist";filters["sorting"]="random";
    settings["download_directory"]=(library/"saved").string();settings["filters"]=filters;settings["searches"]=Json::array({{{"name","Nature \"quiet\""},{"filters",filters}}});
    saveWallhavenSettings(settings);require(loadWallhavenSettings()==settings,"TOML settings did not round-trip");
    require(!fs::exists(configDirectory()/"wallhaven.json"),"Created JSON settings");
    struct stat st{};stat((configDirectory()/"wallhaven.toml").c_str(),&st);require((st.st_mode&0777)==0600,"Settings permissions too broad");
    auto invalid=settings;invalid["api_key"]="never-store-this";rejects([&]{saveWallhavenSettings(invalid);});
    require(loadWallhavenSettings()==settings,"Rejected secret changed settings");
    invalid=settings;invalid["download_directory"]="relative";rejects([&]{saveWallhavenSettings(invalid);});
    for(const auto& f:std::vector<Json>{{{"apikey","bad"}},{{"categories","000"}},{{"purity","100&apikey=bad"}},{{"sorting","nope"}},{{"seed","bad"}},{{"atleast","../file"}}})rejects([&]{validateWallhavenSearch(f);});
    auto source=wallhavenCollectionLink("https://wallhaven.cc/user/some-user/favorites/42");require(source["id"]==42 && source["username"]=="some-user","Collection URL failed");
    require(wallhavenCollectionLink("https://wallhaven.cc/api/v1/collections/some-user/42")["id"]==42,"API URL failed");
    rejects([&]{wallhavenCollectionLink("https://wallhaven.cc.evil.test/user/a/favorites/1");});
    rejects([&]{wallhavenCollectionLink("https://wallhaven.cc/user/a/favorites/1?apikey=secret");});
    auto results=parseWallhaven(listing(Json::array({wallpaper("abc123"),wallpaper("abc124","nsfw")})),library);
    require(results.items.size()==1 && results.items[0].metadata.contains("favorites"),"SFW filtering or metadata failed");
    require(parseWallhaven(listing(Json::array({wallpaper("abc124","nsfw")})),library,"111").items.size()==1,"Explicit rating filter failed");
    Json received;std::string endpoint;
    WallhavenClient client("",nullptr,[&](const auto& path,const auto& params){endpoint=path;received=params;return listing(Json::array({wallpaper("abc123")}));});
    client.search(filters,2,library);require(received["page"]==2 && received["q"]==filters["q"] && endpoint=="search","Search filters lost");
    client.collection(source,3,library);require(endpoint=="collections/some-user/42" && received==Json({{"page",3},{"purity","100"}}),"Collection used unsupported filters");
    auto bad=source;bad["username"]="../settings";rejects([&]{client.collection(bad,1,library);});
    auto searches=Json{{"kind","search"},{"label","Nature"},{"filters",filters},{"limit",24}};
    int requests=0;
    WallhavenClient pages("",nullptr,[&](const auto&,const auto& params){
      ++requests;const int page=params.at("page");if(page==2)require(params["seed"]=="abc123","Random seed lost across pages");
      return listing(Json::array({wallpaper(page==1?"abc123":"abc124")}),page,2);
    });
    auto download=[](const Item& item){fs::create_directories(fs::path(item.path).parent_path());std::ofstream(item.path)<<"cached";writeState(item.path+".source.json",{{"provider","Wallhaven"},{"download",item.url},{"page",item.source},{"wallpaper",item.metadata},{"cache",true}});return fs::path(item.path);};
    syncWallhavenSource(searches,library,pages,nullptr,download);
    require(requests==2 && wallhavenSourceItems(searches).size()==2,"Source did not cache both pages");
    require(!fs::exists(library/"Wallhaven"),"Background sync polluted the permanent library");
    require(isCachedWallhaven(wallhavenSourceItems(searches)[0].path),"Source did not use app cache");
    auto config=changeBuckets({{"action","create"},{"name","Linked"}});const auto bucket=bucketId(config,"Linked");
    config=changeBuckets({{"action","link-wallhaven"},{"bucket",bucket},{"source",searches}});
    require(bucketItems(config,bucket,library).size()==2,"Bucket did not consume cached source");
    config=changeBuckets({{"action","add"},{"bucket",bucket},{"paths",Json::array({wallhavenSourceItems(searches)[0].path})}});
    require(bucketItems(config,bucket,library).size()==2,"Local/source overlap duplicated wallpapers");
    WallhavenClient failure("",nullptr,[](const auto&,const auto&)->Json{throw std::runtime_error("Offline");});
    rejects([&]{syncWallhavenSource(searches,library,failure,nullptr,download);});
    require(wallhavenSourceItems(searches).size()==2 && wallhavenSourceStatus(searches)["error"]=="Offline","Failed sync lost cached wallpapers");
    syncWallhavenSource(searches,library,client,nullptr,download);
    require(wallhavenSourceItems(searches).size()==1 && fs::exists(wallhavenCacheDirectory()/"wallhaven-abc124.jpg"),"Refresh did not update membership without deleting originals");
    const auto folder=library/"bucket-folder";fs::create_directories(folder);
    require(wallhavenDownloadDirectory(config,bucket,settings,library)==library/"saved","Default download folder ignored");
    config=changeBuckets({{"action","add-folder"},{"bucket",bucket},{"paths",Json::array({folder.string()})}});
    require(wallhavenDownloadDirectory(config,bucket,settings,library)==folder,"Bucket folder ignored");
    const auto cached=wallhavenSourceItems(searches).front();
    const auto kept=saveWallhavenItem(cached,folder);
    require(kept==folder/"wallhaven-abc123.jpg" && fs::is_regular_file(kept),"Saved image did not go directly into bucket folder");
    require(!fs::exists(folder/"Wallhaven"),"Save added an unexpected Wallhaven subfolder");
    require(fs::exists(cached.path) && fs::exists(kept.string()+".source.json"),"Keeping a cached image lost playback or provenance");
    // A kept copy replaces its cache twin in bucket membership.
    config=changeBuckets({{"action","remove"},{"bucket",bucket},{"paths",Json::array({cached.path})}});
    require(bucketItems(config,bucket,library).size()==1,"Kept and cached image appeared twice");
    const auto other=library/"other";fs::create_directories(other);
    std::atomic_bool cancelled=false;
    rejects([&]{saveWallhavenItem(cached,other,&cancelled);});
    require(fs::is_empty(other),"Cancelled save left a file behind");
    config=changeBuckets({{"action","add-folder"},{"bucket",bucket},{"paths",Json::array({other.string()})}});
    rejects([&]{wallhavenDownloadDirectory(config,bucket,Json::object(),library);});
    config=changeBuckets({{"action","download-folder"},{"bucket",bucket},{"path",other.string()}});
    require(wallhavenDownloadDirectory(config,bucket,settings,library)==other,"Explicit bucket download folder ignored");
    std::ofstream(kept)<<"user copy";saveWallhavenItem(cached,folder);
    require(fs::file_size(kept)==9,"Saving overwrote an existing file");
    // Retired entries expire; active source entries and user files do not.
    const auto stale=wallhavenCacheDirectory()/"wallhaven-abc124.jpg";
    fs::last_write_time(stale,fs::file_time_type::clock::now()-std::chrono::hours(24*8));
    fs::last_write_time(cached.path,fs::file_time_type::clock::now()-std::chrono::hours(24*8));
    pruneWallhavenCache(config);
    require(!fs::exists(stale) && fs::exists(cached.path) && fs::exists(kept),"Cache cleanup removed an active or permanent image");
    auto changedSource=searches;changedSource["filters"]["q"]="mountains";
    config=changeBuckets({{"action","link-wallhaven"},{"bucket",bucket},{"source",changedSource},{"replace",searches}});
    require(config["buckets"][bucket]["wallhaven"].size()==1 && config["buckets"][bucket]["wallhaven"][0]==changedSource,"Editing filters added another source");
    searches=changedSource;
    config=changeBuckets({{"action","unlink-wallhaven"},{"bucket",bucket},{"source",searches}});
    require(config["buckets"][bucket]["wallhaven"].empty() && fs::exists(wallhavenCacheDirectory()/"wallhaven-abc123.jpg"),"Unlink removed files");
    // A displayed wallpaper remains protected after its source is unlinked.
    writeState(statePath(),{{"version",1},{"outputs",{{"test",{{"path",cached.path},{"mode","cover"}}}}}});
    pruneWallhavenCache(config);
    require(fs::exists(cached.path),"Cleanup removed the displayed wallpaper");
    // The service leaves linked sources alone, even with a refresh requested, until Wallhaven is on.
    setenv("https_proxy","http://127.0.0.1:1",1);setenv("HTTPS_PROXY","http://127.0.0.1:1",1);
    changeBuckets({{"action","link-wallhaven"},{"bucket",bucket},{"source",searches}});
    refreshWallhavenSource(searches);
    const auto before=wallhavenSourceStatus(searches);
    {WallhavenSync sync;std::this_thread::sleep_for(std::chrono::milliseconds(700));}
    require(wallhavenSourceStatus(searches)==before,"Wallhaven refreshed in the background while off");
    saveOnlineSources({.wallhaven=true});
    {
      WallhavenSync sync;
      for(int i=0;i<100 && wallhavenSourceStatus(searches).value("error","").empty();++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    require(!wallhavenSourceStatus(searches).value("error","").empty(),"Turning Wallhaven on did not resume the requested refresh");
    // A missing keyring fails closed; no credential file or plaintext fallback.
    if(argc==2 && std::string(argv[1])=="--keyring") {
      require(std::getenv("BALLPAPER_TEST_KEYRING")!=nullptr,"Use the isolated keyring test runner");
      const std::string dummy="BallpaperIsolatedTestKey123";
      storeWallhavenApiKey("ballpaper-test",dummy);
      auto account=settings;account["connected"]=true;account["username"]="ballpaper-test";saveWallhavenSettings(account);
      require(wallhavenApiKey()==dummy,"Keyring lookup did not return stored key");
      std::ifstream input(configDirectory()/"wallhaven.toml");const std::string contents((std::istreambuf_iterator<char>(input)),{});
      require(contents.find(dummy)==std::string::npos,"Key leaked into TOML settings");
      removeWallhavenApiKey("ballpaper-test");rejects([&]{wallhavenApiKey();});
    } else {
      setenv("DBUS_SESSION_BUS_ADDRESS","unix:path=/nonexistent",1);
      rejects([&]{storeWallhavenApiKey("test-user","abc123");});
      require(!fs::exists(configDirectory()/"wallhaven.json") && loadWallhavenSettings()==settings,"Keyring failure changed config");
    }
    std::cout<<"Wallhaven TOML, credential rejection, filters, collections, metadata, linked-source sync and offline retention passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(temp);return result;
}
