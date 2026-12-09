#include "app_palette.h"
#include "appearance.h"
#include "colour_picker.h"
#include <fstream>
#include <iostream>
#include <cstdlib>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main() {
  auto temp=(fs::temp_directory_path()/"ballpaper-app-palette-XXXXXX").string();if(!mkdtemp(temp.data()))return 1;
  setenv("XDG_CONFIG_HOME",temp.c_str(),1);int result=0;
  try {
    AppPaletteFollower follow;follow.refresh("noctalia");require(follow.palette==AppPalette{},"Missing input lost defaults");
    Json data{{"version",1},{"mode","light"},{"colors",Json::object()}};
    for(const auto* role:{"primary","on_primary","secondary","tertiary","surface","on_surface","on_surface_variant",
      "surface_container_low","surface_container","surface_container_high","surface_container_highest","outline","error","on_error"})
      data["colors"][role]="#abcdef";
    data["colors"]["primary"]="#123456";data["colors"]["on_surface"]="#001122";
    writeState(noctaliaAppPalettePath(),data);follow.refresh("noctalia");
    require(follow.palette.primary==0x123456 && follow.palette.onSurface==0x001122 && follow.palette.mode=="light","Resolved roles or mode lost");
    const auto good=follow.palette;
    for(const auto& bad:{Json{{"version",2}},Json{{"version",1},{"mode","bad"}},Json{{"version",1},{"mode","light"},{"colors",{{"primary","#nothex"}}}}}) {
      writeState(noctaliaAppPalettePath(),bad);follow.refresh("noctalia");require(follow.palette==good,"Invalid update replaced last valid palette");
    }
    std::ofstream(noctaliaAppPalettePath())<<"{partial";follow.refresh("noctalia");require(follow.palette==good,"Partial write replaced palette");
    fs::remove(noctaliaAppPalettePath());follow.refresh("noctalia");require(follow.palette==good,"Removed input lost last valid palette");
    data["colors"]["primary"]="#fedcba";data["mode"]="dark";writeState(noctaliaAppPalettePath(),data);follow.refresh("noctalia");
    require(follow.palette.primary==0xfedcba && follow.palette.mode=="dark","Valid replacement did not recover");
    Appearance appearance;appearance.colourSource="noctalia";saveAppearance(appearance);
    require(loadAppearance()==appearance,"Colour source did not persist");refreshBorderTheme();
    require(resolvedBorderColour("#123456","primary")=="#fedcba","Theme-linked border did not follow Noctalia");
    require(resolvedBorderColour("#123456","")=="#123456","Custom border was overwritten");
    follow.refresh("builtin");require(follow.palette==AppPalette{},"Built-in did not restore defaults");
    appearance.colourSource="bad";bool rejected=false;try{saveAppearance(appearance);}catch(...){rejected=true;}
    require(rejected && loadAppearance().colourSource=="noctalia","Invalid source overwrote settings");
    std::cout<<"App palette validation, recovery, source persistence and border following passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(temp);return result;
}
