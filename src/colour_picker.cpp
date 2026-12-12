#include "colour_picker.h"
#include "theme_targets.h"
#include "appearance.h"
#include "app_palette.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
namespace ballpaper {
HsvColour hsvFromHex(const std::string& hex) {
  if(!validHex(hex))return {};
  const auto rgb=std::stoul(hex.substr(1),nullptr,16);
  const float r=((rgb>>16)&255)/255.F,g=((rgb>>8)&255)/255.F,b=(rgb&255)/255.F;
  const float high=std::max({r,g,b}),low=std::min({r,g,b}),delta=high-low;
  float h=delta==0?0:high==r?(g-b)/delta:high==g?(b-r)/delta+2:(r-g)/delta+4;
  return {std::fmod(h/6+1,1.F),high==0?0:delta/high,high};
}
std::string hsvToHex(HsvColour c) {
  c.hue=std::fmod(std::max(0.F,c.hue),1.F);c.saturation=std::clamp(c.saturation,0.F,1.F);c.value=std::clamp(c.value,0.F,1.F);
  const float h=c.hue*6,chroma=c.value*c.saturation,x=chroma*(1-std::abs(std::fmod(h,2.F)-1)),m=c.value-chroma;
  const std::array<std::array<float,3>,6> sectors{{{chroma,x,0},{x,chroma,0},{0,chroma,x},{0,x,chroma},{x,0,chroma},{chroma,0,x}}};
  const auto& rgb=sectors[static_cast<int>(h)%6];char hex[8];
  std::snprintf(hex,sizeof(hex),"#%02x%02x%02x",static_cast<unsigned>(std::lround((rgb[0]+m)*255)),static_cast<unsigned>(std::lround((rgb[1]+m)*255)),static_cast<unsigned>(std::lround((rgb[2]+m)*255)));
  return hex;
}
namespace {
BorderTheme loadTheme() {
  BorderTheme result{{{{"primary","Primary","#eac59b"},{"secondary","Secondary","#adbcd2"},{"tertiary","Tertiary","#92c8be"},
    {"outline","Outline","#68717d"},{"text","Text","#ece9e3"},{"surface","Surface","#20252c"}}},"Default theme · save a palette in Colours to use its colours"};
  try {
    static AppPaletteFollower incoming;
    const auto source=loadAppearance().colourSource;
    incoming.refresh(source);
    if(source=="noctalia" || source=="ballpaper") {
      const auto& p=incoming.palette;
      const std::array values{p.primary,p.secondary,p.tertiary,p.outline,p.onSurface,p.surface};
      for(std::size_t i=0;i<values.size();++i) {
        char hex[8];std::snprintf(hex,sizeof(hex),"#%06x",values[i]);result.colours[i].hex=hex;
      }
      result.source=incoming.status;return result;
    }
    const auto path=palettePath();if(!fs::exists(path) || fs::file_size(path)>1024*1024)return result;
    std::ifstream input(path);const auto palette=Json::parse(input);validatePalette(palette);
    const auto mode=palette.value("mode","dark");
    const auto values=noctaliaPalette(palette).at(mode);
    const auto keys=palette.contains("theme")?std::array{"primary","secondary","tertiary","outline_variant","on_surface","surface"}:std::array{"mPrimary","mSecondary","mTertiary","mOutline","mOnSurface","mSurface"};
    for(std::size_t i=0;i<keys.size();++i)result.colours[i].hex=values.at(keys[i]);
    result.source="Saved Ballpaper theme · "+mode+" · follows palette changes";
  }catch(const std::exception&){}
  return result;
}
BorderTheme& currentTheme(){static auto value=loadTheme();return value;}
}
const BorderTheme& borderTheme(){return currentTheme();}
bool refreshBorderTheme(){auto next=loadTheme();if(next==currentTheme())return false;currentTheme()=std::move(next);return true;}
bool validBorderThemeRole(const std::string& role){const std::array roles{"","primary","secondary","tertiary","outline","text","surface"};return std::ranges::find(roles,role)!=roles.end();}
std::string resolvedBorderColour(const std::string& custom,const std::string& role){
  for(const auto& c:borderTheme().colours)if(c.role==role)return c.hex;
  return custom;
}
}
