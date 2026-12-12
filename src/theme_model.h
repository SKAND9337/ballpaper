#pragma once
#include "theme.h"
namespace ballpaper {
inline constexpr int themeVersion = 2;
std::string themeIdentity(const std::string &value);
Json upgradeTheme(Json palette);
Json makeTheme(Json colours, Json source, Json recipe = {}, const std::string &wallpaper = "");
void resolveTheme(Json &palette);
void setThemeAdjustment(Json &palette, const std::string &mode, const std::string &scope, const Json &values);
void resetThemeRole(Json &palette, const std::string &mode, const std::string &role);
void resetThemeAdjustments(Json &palette, const std::string &mode, const std::string &scope);
void regenerateTheme(Json &palette, Json replacement);
void setThemePolicy(Json &palette, const std::string &policy);
std::string themeMode(const std::string &policy);
double colourContrast(const std::string &foreground, const std::string &background);
void improveThemeContrast(Json &palette, const std::string &mode, const std::string &foreground,
                          const std::string &background, double minimum = 4.5);
std::vector<std::string> themeRoleAliases(const Json &palette, const std::string &role);
std::string themeRoleGroup(const std::string &role);
bool themeEdited(const Json &palette);
class ThemeHistory {
  std::vector<Json> past, future;

public:
  void remember(const Json &value);
  bool undo(Json &value);
  bool redo(Json &value);
  void clear() {
    past.clear();
    future.clear();
  }
};
std::vector<std::string> generationSchemes();
Json generateNativePalette(const fs::path &image, const std::string &scheme,
                           const std::atomic_bool *alive = nullptr);
Json builtinTheme(const std::string &name);
std::vector<std::string> builtinThemeNames();
Json importNoctaliaPalette(const fs::path &file, Json source);
Json resolveNoctaliaParameters(const Json &original, const Json &parameters);
void applyNoctaliaParameters(Json &palette, const Json &parameters);
Json exportNoctaliaPalette(const Json &palette);
Json legacyThemeRoles(const Json &colours);
} // namespace ballpaper
