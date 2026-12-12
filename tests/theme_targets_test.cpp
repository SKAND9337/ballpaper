#include "theme_targets.h"
#include <cstdlib>
#include <iostream>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <array>
using namespace ballpaper;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
double luminance(const std::string& hex) {
  double sum = 0;
  const double weights[] = {.2126, .7152, .0722};
  for (int i = 0; i < 3; ++i) {
    const double c = std::stoi(hex.substr(1+i*2, 2), nullptr, 16) / 255.;
    sum += weights[i] * (c <= .04045 ? c / 12.92 : std::pow((c+.055)/1.055, 2.4));
  }
  return sum;
}
double contrast(const Json& first, const Json& second) {
  const double a = luminance(first.get<std::string>()), b = luminance(second.get<std::string>());
  return (std::max(a,b)+.05)/(std::min(a,b)+.05);
}
int main() {
  std::string directory = (fs::temp_directory_path() / "ballpaper-theme-test-XXXXXX").string();
  if (!mkdtemp(directory.data())) return 1;
  setenv("XDG_CONFIG_HOME", directory.c_str(), 1);
  unsetenv("NOCTALIA_CONFIG_HOME");
  int result = 0;
  try {
    require(loadThemeSettings().targets == std::vector<std::string>{"ballpaper"} && !loadThemeSettings().followWallpaper, "Automatic theming must be opt-in");
    ThemeSettings settings{{"noctalia", "hellwal"}, true, "neon"};
    saveThemeSettings(settings);
    require(loadThemeSettings() == settings, "Theme settings did not persist");
    settings.targets = {"unknown"};
    bool rejected = false;
    try { saveThemeSettings(settings); } catch (...) { rejected = true; }
    require(rejected && loadThemeSettings().targets.size() == 2, "Invalid target changed saved settings");
    require(noctaliaPalettePath() == fs::path(directory) / "noctalia/palettes/ballpaper.json", "XDG path ignored");
    setenv("NOCTALIA_CONFIG_HOME", (directory + "/custom").c_str(), 1);
    require(noctaliaPalettePath() == fs::path(directory) / "custom/noctalia/palettes/ballpaper.json", "Noctalia override ignored");
    Json palette{{"generator", "hellwal"}};
    for (int i = 0; i < 16; ++i) {
      palette["colors"]["color" + std::to_string(i)]["dark"]["color"] = i == 0 ? "#101010" : "#eeeeee";
      palette["colors"]["color" + std::to_string(i)]["light"]["color"] = i == 0 ? "#fafafa" : "#111111";
    }
    // Terminal edits stay exact; shell accents can change lightness for readability.
    palette["colors"]["color4"]["dark"]["color"] = "#123456";
    palette["colors"]["color0"]["light"]["color"] = "#777777";
    palette["colors"]["color15"]["light"]["color"] = "#888888";
    const auto exported = noctaliaPalette(palette);
    require(exported["dark"]["mPrimary"] != "#123456", "Unreadable heading accent was left unchanged");
    require(exported["dark"]["mSurfaceVariant"] != "#eeeeee", "Panel fill used ANSI bright black");
    require(exported["dark"]["terminal"]["bright"]["black"] == "#eeeeee", "Shell mapping changed the ANSI palette");
    for (const auto* mode : {"dark", "light"}) {
      require(exported[mode].size() == 17, "Missing Noctalia roles or terminal palette");
      for (const auto& role : exported[mode].items())
        if (role.key() != "terminal") require(validHex(role.value()), "Invalid exported colour");
      require(exported[mode]["terminal"]["normal"].size() == 8 && exported[mode]["terminal"]["bright"].size() == 8,
              "ANSI terminal colours missing");
      require(exported[mode]["terminal"]["normal"]["blue"] == palette["colors"]["color4"][mode]["color"], "ANSI mapping changed");
    }
    std::vector<std::string> tinted;
    for (const auto* accent : {"#7a1e1e", "#66ccff", "#8d400a", "#000000", "#ffffff", "#777777", "#00ff00", "#0000ff"}) {
      for (const auto* mode : {"dark", "light"}) {
        palette["colors"]["color0"][mode]["color"] = std::string(mode) == "dark" ? "#000000" : "#ffffff";
        palette["colors"]["color15"][mode]["color"] = std::string(mode) == "dark" ? "#dddddd" : "#333333";
        for (const int i : {1,4,5,6}) palette["colors"]["color"+std::to_string(i)][mode]["color"] = accent;
      }
      const auto mapped = noctaliaPalette(palette);
      tinted.push_back(mapped["dark"]["mSurfaceVariant"]);
      for (const auto* mode : {"dark", "light"}) {
        const auto& variant = mapped[mode];
        for (const auto* surface : {"mSurface", "mSurfaceVariant", "mHover"}) {
          for (const auto* text : {"mPrimary", "mSecondary", "mTertiary", "mError", "mOnSurface", "mOnSurfaceVariant", "mOnHover"})
            require(contrast(variant[text], variant[surface]) >= 4.5, "Shell text has insufficient contrast");
        }
        for (const std::string role : {"Primary", "Secondary", "Tertiary", "Error"})
          require(contrast(variant["m"+role], variant["mOn"+role]) >= 4.5, "Text on accent fill has insufficient contrast");
        const double surface = luminance(variant["mSurface"]), container = luminance(variant["mSurfaceVariant"]);
        if (std::string(mode) == "dark") require(surface < container && container < .08, "Dark surfaces washed out or lost their hierarchy");
        else require(surface > container && container > .65, "Light surfaces became dark or lost their hierarchy");
        require(variant["terminal"]["normal"]["blue"] == accent, "Shell adaptation modified terminal colours");
      }
      if (std::string(accent) == "#66ccff") require(mapped["dark"]["mPrimary"] == accent, "Already-readable cyan changed unnecessarily");
    }
    require(tinted[0] != tinted[1] && tinted[1] != tinted[2] && tinted[0] != tinted[2], "Different accents produced identical surfaces");
    for (const auto index : {3,4,5}) require(tinted[index].substr(1,2) == tinted[index].substr(3,2)
      && tinted[index].substr(3,2) == tinted[index].substr(5,2), "Neutral wallpaper gained an invented tint");
    palette["colors"].erase("color3"); rejected = false;
    try { noctaliaPalette(palette); } catch (...) { rejected = true; }
    require(rejected, "Incomplete palette was exported");
    std::cout << "theme target settings, mappings and contrast passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(directory);
  return result;
}
