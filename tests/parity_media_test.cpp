#include "providers.h"
#include "palette_library.h"
#include "playback_policy.h"
#include "image_adjustments.h"
#include "look_pack.h"
#include "appearance.h"
#include "online_sources.h"
#include "layer_config.h"
#include "settings.h"
#include "theme.h"
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void check(bool v,const char* text){if(!v)throw std::runtime_error(text);}
template<class F>void rejects(F fn){bool rejected=false;try{fn();}catch(...){rejected=true;}check(rejected,"Invalid input accepted");}
int main() {
  char pattern[]="/tmp/ballpaper-parity-media-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);setenv("XDG_STATE_HOME",(root/"state").c_str(),1);setenv("XDG_CACHE_HOME",(root/"cache").c_str(),1);
    const auto bing=searchBing(root,"en-GB",nullptr,[](const auto& url){check(url.find("mkt=en-GB")!=std::string::npos,"Bing market lost");return Json{{"images",Json::array({{{"startdate","20261212"},{"urlbase","/th?id=OHR.Winter_EN-GB1"},{"title","Winter"},{"copyright","Artist"}},{{"startdate","../../"},{"urlbase","https://evil.invalid/image"}}})}};});
    check(bing.items.size()==1 && bing.items[0].url=="https://www.bing.com/th?id=OHR.Winter_EN-GB1_UHD.jpg","Bing parsing failed");
    check(bing.items[0].artist=="Artist" && bing.items[0].metadata["provider"]=="Bing","Attribution lost");
    rejects([&]{searchBing(root,"../bad",nullptr,[](const auto&){return Json::object();});});
    const auto videos=parseYouTube({{"entries",Json::array({{{"id","abcdefghijk"},{"title","A video"},{"channel","Artist"},{"duration",12}},{{"id","../bad"}},{{"id","ABCDEFGHIJK"},{"live_status","is_live"}}})}},root);
    check(videos.items.size()==1 && isVideo(videos.items[0].path) && videos.items[0].metadata["duration"]==12,"YouTube result validation failed");
    const auto nullable=parseYouTube({{"entries",Json::array({nullptr,{{"id",nullptr}},{{"id","abcdefghijk"},{"title",nullptr},{"channel",nullptr},{"duration",nullptr}}})}},root);
    check(nullable.items.size()==1 && nullable.items[0].name=="abcdefghijk","Nullable YouTube metadata broke discovery");
    rejects([]{onlineThumbnail("https://evil.invalid/image.jpg");});
    auto forecast=refreshWeather({{"latitude",51.5},{"longitude",0}},nullptr,[](const auto&){return Json{{"current",{{"weather_code",95},{"wind_speed_10m",70}}}};});
    check(forecast["weather"]=="stormy" && weatherKind(75,0)=="snowy" && weatherKind(0,45)=="windy" && weatherKind(500,0).empty(),"Weather classification failed");
    Json palette{{"generator","hellwal"},{"mode","dark"},{"wallpaper",(root/"wall.png").string()},{"colors",{{"color0",{{"dark",{{"color","#123456"}}},{"light",{{"color","#abcdef"}}}}}}}};
    saveNamedPalette("My / palette",palette);check(listNamedPalettes()==Json::array({"My / palette"}),"Palette name escaping failed");
    check(loadNamedPalette("My / palette")["colors"]["color0"]["dark"]==palette["colors"]["color0"]["dark"],"Named palette roundtrip failed");
    saveWallpaperPalette(root/"wall.png",palette);check(loadWallpaperPalette(root/"wall.png")->at("colors")["color0"]["light"]==palette["colors"]["color0"]["light"],"Wallpaper palette did not restore");
    check(!loadWallpaperPalette(root/"other.png"),"Wallpaper profiles leaked");removeNamedPalette("My / palette");check(listNamedPalettes().empty(),"Palette removal failed");
    ImageAdjustments settings;settings.effects={{"grayscale",100},{"invert",100}};
    const auto value=imageAdjustmentsJson(settings);check(parseImageAdjustments(value)==settings,"Effect stack persistence failed");
    std::vector<std::uint8_t> pixels{255,0,0,77};adjustImagePixels(pixels,settings,1,1);check(pixels[0]==201 && pixels[1]==201 && pixels[2]==201 && pixels[3]==77,"Ordered effects or alpha preservation failed");
    settings.effects={{"sepia",100},{"invert",100}};std::vector<std::uint8_t> first{20,80,150,255},second=first;adjustImagePixels(first,settings);std::reverse(settings.effects.begin(),settings.effects.end());adjustImagePixels(second,settings);check(first!=second,"Effects were not applied in order");
    settings.effects={{"blur",100}};pixels.assign(9*9*4,0);pixels[(4*9+4)*4]=255;pixels[(4*9+4)*4+3]=77;adjustImagePixels(pixels,settings,9,9);check(pixels[(4*9+4)*4]<255 && pixels[(4*9+3)*4]>0 && pixels[(4*9+4)*4+3]==77,"Blur did not spread colour / preserve alpha");
    rejects([]{parseImageAdjustments({{"effects",Json::array({{{"kind","bogus"},{"amount",100}}})}});});
    const Json assignments{{"A",{{"path","/same.mp4"},{"muted",false},{"volume",40}}},{"B",{{"path","/same.mp4"},{"muted",false},{"volume",90}}},{"C",{{"path","/other.mp4"},{"muted",false}}}};
    ScheduleContext power;auto policy=defaultPlaybackPolicy();auto audio=effectivePlayback(assignments,power,policy);
    check(!audio["A"]["muted"].get<bool>() && audio["B"]["duplicate_audio"] && !audio["C"]["muted"].get<bool>(),"Duplicate audio arbitration failed");
    auto muted=assignments;muted["A"]["muted"]=true;audio=effectivePlayback(muted,power,policy);check(!audio["B"]["muted"].get<bool>(),"Muted leader did not transfer audio");
    power.externalPower=false;power.battery=10;policy["pause_below_percent"]=20;audio=effectivePlayback(assignments,power,policy);check(audio["A"]["paused"],"Battery pause not applied");
    power.externalPower=true;audio=effectivePlayback(assignments,power,policy);check(!audio["A"]["paused"].get<bool>(),"Power recovery retained automatic pause");
    savePlaybackPolicy(policy);check(loadPlaybackPolicy()==policy,"Playback policy did not persist");
    Appearance look;look.opacity=43;saveAppearance(look);
    LayerConfig layout;layout.directory=(root/"private-wallpapers").string();saveLayerConfig(layout);
    writeState(palettePath(),palette);
    writeSettings(settingsPath("hooks.toml"),{{"argv",{"private-command"}}});
    saveOnlineSources({.bing=true});
    auto pack=makeLookPack();check(!pack["settings"].contains("hooks") && !pack["settings"]["layer"].contains("directory") && !pack["settings"]["palette"].contains("wallpaper"),"Look pack exported private paths or commands");
    check(!pack["settings"]["layer"].contains("desktop_frost"),"Look pack exported the local capture opt-in");
    writeSettings(root/"look.toml",pack);check(readSettings(root/"look.toml")==pack,"Look pack TOML roundtrip failed");
    auto badPack=pack;badPack["settings"]["appearance"]["background_opacity"]=200;
    rejects([&]{importLookPack(badPack);});check(loadAppearance().opacity==43,"Invalid pack changed existing appearance");
    badPack=pack;badPack["settings"]["hooks"]={{"version",1}};rejects([&]{importLookPack(badPack);});
    badPack=pack;badPack["settings"]["schedule_transition"]={{"effect","custom-abc"}};rejects([&]{validateLookPack(badPack);});
    pack["settings"]["appearance"]["background_opacity"]=64;pack["settings"]["layer"]["directory"]="/unwanted";
    pack["settings"]["layer"]["desktop_frost"]=true;
    const auto backup=importLookPack(pack);
    check(loadAppearance().opacity==64 && readSettings(backup/"appearance.toml")["background_opacity"]==43,"Look import or backup failed");
    check(!pack["settings"].contains("online-sources") && loadOnlineSources()==OnlineSources{.bing=true},"Look pack carried online source choices");
    check(loadLayerConfig().directory==layout.directory,"Look import replaced wallpaper directory");
    check(!loadLayerConfig().desktopFrost,"Look import enabled desktop capture without opt-in");
    layout.desktopFrost=true;saveLayerConfig(layout);
    pack["settings"]["layer"]["desktop_frost"]=false;importLookPack(pack);
    check(loadLayerConfig().desktopFrost,"Look import discarded the local capture opt-in");
    fs::remove_all(root);std::cout<<"Provider, palette, effect and playback checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
