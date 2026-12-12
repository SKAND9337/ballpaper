#include "theme_model.h"
#include "theme_targets.h"
#include "noctalia_transfer.h"
#include "palette_library.h"
#include "settings.h"
#include <fstream>
#include <thread>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void check(bool okay, const std::string &message) {
  if (!okay)
    throw std::runtime_error(message);
}
template <class F> void rejects(F fn) {
  bool failed = false;
  try {
    fn();
  } catch (...) {
    failed = true;
  }
  check(failed, "Invalid input was accepted");
}
Json read(const fs::path &p) { return Json::parse(std::ifstream(p)); }
int main(int, char **argv) {
  char temporary[] = "/tmp/ballpaper-portable-theme-XXXXXX";
  const fs::path root = mkdtemp(temporary);
  try {
    const fs::path fixtures = argv[1];
    const auto image = root / "wall.png";
    fs::copy_file(fixtures / "source.png", image);
    setenv("XDG_CONFIG_HOME", (root / "config").c_str(), 1);
    setenv("XDG_STATE_HOME", (root / "state").c_str(), 1);
    setenv("XDG_CACHE_HOME", (root / "cache").c_str(), 1);
    setenv("XDG_CONFIG_DIRS", (root / "system").c_str(), 1);
    setenv("PATH", "/nonexistent", 1);
    unsetenv("NOCTALIA_CONFIG_HOME");
    unsetenv("NOCTALIA_STATE_HOME");
    const auto schemes = generationSchemes();
    check(schemes.size() == 10, "Wrong native scheme count");
    for (const auto &scheme : schemes) {
      auto p = generatePalette(image, scheme);
      validatePalette(p);
      check(p["colors"].size() == 74, "Incomplete generated roles: " + scheme);
      check(p["theme"]["recipe"]["scheme"] == scheme, "Scheme identity lost");
      check(!themeEdited(p), "Unedited generated theme incorrectly marked edited");
      check(p["theme"]["source"]["wallpaper"] == image.string(), "Generation image provenance missing");
      auto rebound = p;
      rebound["wallpaper"] = (root / "different-wallpaper.png").string();
      saveNamedPalette("Provenance", rebound);
      check(loadNamedPalette("Provenance")["theme"]["source"]["wallpaper"] == image.string(),
            "Changing association must not change the colour source image");
      for (const auto *mode : {"dark", "light"})
        for (const auto &[role, value] : p["colors"].items())
          check(validHex(value.at(mode).at("color")), "Invalid generated role: " + role);
    }
    const auto goldens = read(fixtures / "preprocessing.json");
    for (const auto &[filename, schemes] : goldens.items())
      for (const auto &[scheme, expected] : schemes.items()) {
        const auto actual = generatePalette(fixtures / filename, scheme);
        for (const auto *mode : {"dark", "light"})
          for (const auto &[role, value] : expected[mode].items())
            check(actual["colors"][role][mode]["color"] == value,
                  "Pinned upstream mismatch: " + filename + "/" + scheme + "/" + mode + "/" + role);
      }
    for (const auto &name : builtinThemeNames())
      validatePalette(builtinTheme(name));
    std::atomic_bool cancelled = false;
    rejects([&] { generatePalette(image, schemes.front(), &cancelled); });
    auto transformed = generatePalette(image, schemes.front());
    const auto untransformed = transformed["theme"]["original"];
    applyNoctaliaParameters(transformed, {{"pure_black_dark", true}, {"terminal_colors", "standard"}});
    check(transformed["theme"]["original"] == untransformed &&
              transformed["colors"]["surface"]["dark"]["color"] == "#000000",
          "Source transforms destroyed original or did not apply");
    applyNoctaliaParameters(transformed, Json::object());
    check(transformed["colors"]["surface"]["dark"] == untransformed["surface"]["dark"],
          "Source transforms cannot be reversed");
    auto p = generatePalette(image, schemes.front());
    const auto original = p["theme"]["original"];
    setThemeAdjustment(p, "dark", "all", {{"hue", 24}, {"saturation", 130}});
    check(p["colors"]["primary"]["dark"] != original["primary"]["dark"], "Adjustment has no effect");
    setPaletteRole(p, "primary", "dark", "#AbCdEf");
    setThemeAdjustment(p, "dark", "role:primary", {{"brightness", 35}});
    check(p["colors"]["primary"]["dark"]["color"] == "#AbCdEf",
          "Manual override lost precedence or spelling");
    check(p["colors"]["primary"]["light"] == original["primary"]["light"], "Dark edit changed light variant");
    check(themeEdited(p), "Edited theme not identified");
    auto snapshot = p;
    ThemeHistory history;
    history.remember(p);
    resetThemeRole(p, "dark", "primary");
    check(history.undo(p) && p == snapshot, "Undo did not restore exact draft");
    check(history.redo(p) && p != snapshot, "Redo failed");
    resetThemeAdjustments(p, "dark", "*");
    check(p["colors"]["primary"]["dark"] == original["primary"]["dark"], "Reset did not restore original");
    check(!themeEdited(p), "Reset theme incorrectly marked edited");
    resetThemeRole(p, "light", "primary");
    resetThemeAdjustments(p, "light", "all");
    setPaletteRole(p, "primary", "dark", "#ABCDEF");
    regenerateTheme(p, generatePalette(image, "vibrant"));
    check(p["colors"]["primary"]["dark"]["color"] == "#ABCDEF" && p["theme"]["recipe"]["scheme"] == "vibrant",
          "Regeneration discarded edits");
    check(std::abs(colourContrast("#ffffff", "#000000") - 21) < .0001 &&
              colourContrast("#abcdef", "#abcdef") == 1,
          "Contrast computation wrong");
    setPaletteRole(p, "primary", "dark", "#777777");
    setPaletteRole(p, "surface", "dark", "#777777");
    improveThemeContrast(p, "dark", "primary", "surface");
    check(colourContrast(p["colors"]["primary"]["dark"]["color"], "#777777") >= 4.5,
          "Explicit readability action failed");
    setThemePolicy(p, "auto");
    check(p["theme"]["mode_policy"] == "auto", "Auto preference lost");
    Json legacy = {
        {"generator", "hellwal"},
        {"mode", "light"},
        {"wallpaper", image.string()},
        {"colors", {{"color0", {{"dark", {{"color", "#AbCdEf"}}}, {"light", {{"color", "#FEDCBA"}}}}}}}};
    const auto name = "My / old palette";
    writeSettings(configDirectory() / "palettes" / (themeIdentity(name) + ".toml"),
                  {{"version", 1}, {"name", name}, {"palette", legacy}});
    writeSettings(configDirectory() / "wallpaper-palettes" / (themeIdentity(image.string()) + ".toml"),
                  {{"version", 1}, {"wallpaper", image.string()}, {"palette", legacy}});
    auto migrated = loadNamedPalette(name);
    check(migrated["colors"]["color0"]["dark"]["color"] == "#AbCdEf" &&
              migrated["wallpaper"] == image.string(),
          "Migration lost colours or wallpaper");
    setPaletteRole(migrated, "color0", "dark", "#123456");
    check(migrated["colors"]["terminal_normal_black"]["dark"]["color"] == "#123456",
          "Legacy ANSI edit did not reach terminal role");
    resetThemeRole(migrated, "dark", "terminal_normal_black");
    check(migrated["colors"]["color0"]["dark"]["color"] == "#AbCdEf", "Legacy ANSI reset lost original");
    check(readSettings(configDirectory() / "palettes" / (themeIdentity(name) + ".toml"))["version"] == 2,
          "Migration not persisted");
    check(loadWallpaperPalette(image)->at("colors")["color0"]["light"]["color"] == "#FEDCBA",
          "Wallpaper migration lost colours");
    const auto installation = root / "installation", config = installation / "config",
               state = installation / "state";
    auto built = builtinTheme(builtinThemeNames().front());
    auto asset = exportNoctaliaPalette(built);
    asset.erase("ballpaper");
    asset["dark"]["primary"] = "#aBcDeF";
    asset["metadata"] = {{"author", "Fixture"}, {"unfamiliar", 42}};
    writeState(config / "palettes/Custom.json", asset);
    writeState(state / "community-palettes/Community%20%2F%20blue.json", asset);
    const auto builtinName = builtinThemeNames().front();
    Json favorites = Json::array({{{"path", (root / "builtin.png").string()},
                                   {"palette_source", "builtin"},
                                   {"builtin_palette", builtinName},
                                   {"theme_mode", "auto"}},
                                  {{"path", (root / "custom.png").string()},
                                   {"palette_source", "custom"},
                                   {"custom_palette", "Custom"},
                                   {"theme_mode", "light"}},
                                  {{"path", (root / "community.png").string()},
                                   {"palette_source", "community"},
                                   {"community_palette", "Community / blue"}},
                                  {{"path", (root / "generated.png").string()},
                                   {"palette_source", "wallpaper"},
                                   {"wallpaper_scheme", "soft"}},
                                  {{"path", (root / "plain.png").string()}},
                                  {{"path", (root / "missing.png").string()},
                                   {"palette_source", "custom"},
                                   {"custom_palette", "Unavailable"}}});
    fs::copy_file(image, root / "generated.png");
    writeSettings(installation / "included.toml",
                  {{"theme", {{"mode", "light"}}}, {"wallpaper", {{"favorite", favorites}}}});
    writeSettings(
        config / "00-root.toml",
        {{"include", {{"autoload", false}, {"files", {"../included.toml"}}}}, {"theme", {{"mode", "dark"}}}});
    writeSettings(config / "99-ignored.toml", {{"wallpaper", {{"favorite", Json::array()}}}});
    writeSettings(state / "settings.toml", {{"theme", {{"mode", "auto"}}}});
    auto report = importNoctaliaThemes({.source = installation});
    check(report["imported"] == 6 && report["issues"].size() == 6,
          "Import sources/includes/state failed: " + report.dump());
    auto custom = loadWallpaperPalette(root / "custom.png");
    check(custom && (*custom)["colors"]["primary"]["dark"]["color"] == "#aBcDeF" &&
              (*custom)["theme"]["mode_policy"] == "light",
          "Custom colours or policy changed");
    check((*custom)["theme"]["extensions"]["noctalia"]["palette"]["metadata"]["unfamiliar"] == 42,
          "Unfamiliar metadata lost");
    check(loadWallpaperPalette(root / "community.png")->at("theme")["mode_policy"] == "auto",
          "State precedence ignored");
    const auto importedNames = listNamedPalettes();
    check(std::ranges::find(importedNames, Json("Custom (import 2)")) == importedNames.end(),
          "Asset and its favourite imported twice");
    auto repeated = importNoctaliaThemes({.source = installation});
    check(repeated["repeated"] == 6, "Repeated imports are not idempotent");
    auto originalNames = listNamedPalettes();
    auto conflictAsset = asset;
    conflictAsset["dark"]["primary"] = "#112233";
    writeState(config / "palettes/Custom.json", conflictAsset);
    report = importNoctaliaThemes({.source = installation});
    check(listNamedPalettes().size() > originalNames.size(), "Name collision silently overwrote theme");
    check(loadWallpaperPalette(root / "custom.png")->at("colors") == custom->at("colors"),
          "Repeated import overwrote association");
    const auto destination = root / "export";
    writeSettings(destination / "config/unrelated.toml", {{"private", {{"token", "do-not-copy"}}}});
    writeSettings(destination / "state/settings.toml",
                  {{"wallpaper", {{"favorite", Json::array({{{"path", "/unrelated.png"}}})}}}});
    auto exported = exportNoctaliaThemes(destination);
    check(exported["favorites"].get<int>() >= 7, "Export dropped favourites");
    check(!readSettings(destination / "config/ballpaper.toml").contains("private"),
          "Export copied unrelated config");
    const auto exportedFavorites =
        readSettings(destination / "config/ballpaper.toml")["wallpaper"]["favorite"];
    for (const auto &f : exportedFavorites) {
      const auto path = f.value("path", "");
      if (path == (root / "builtin.png").string())
        check(f["palette_source"] == "builtin" && f["theme_mode"] == "auto",
              "Built-in export identity/policy lost");
      if (path == (root / "community.png").string())
        check(f["palette_source"] == "community", "Community export identity lost");
      if (path == (root / "generated.png").string())
        check(f["palette_source"] == "wallpaper" && f["wallpaper_scheme"] == "soft", "Generated recipe lost");
    }
    // Native Noctalia's actual exported TOML bundle uses state_settings.content.
    const auto configBundle = root / "noctalia-export.toml";
    writeSettings(
        configBundle,
        {{"config_sources",
          Json::array({{{"path", "/offline/config/a.toml"},
                        {"load_order", 0},
                        {"content", "[theme]\nmode='light'\n[[wallpaper.favorite]]\npath='/"
                                    "export-builtin.png'\npalette_source='builtin'\nbuiltin_palette='" +
                                        builtinName + "'\n"}}})},
         {"state_settings", {{"content", "[theme]\nmode='auto'\n"}}}});
    auto nativeReport = importNoctaliaThemes({.source = configBundle});
    check(nativeReport["imported"] == 1 &&
              loadWallpaperPalette("/export-builtin.png")->at("theme")["mode_policy"] == "auto",
          "Native exported config/state bundle incompatible");
    const auto bundle = read(destination / "ballpaper-themes.json");
    check(bundle["associations"].size() >= 6, "Portable associations missing");
    const auto nativeCustom = exportNoctaliaPalette(p);
    writeState(root / "edited.json", nativeCustom);
    auto again = importNoctaliaPalette(root / "edited.json", {{"kind", "custom"}});
    check(again["colors"] == p["colors"] && again["theme"] == p["theme"],
          "Edited palette roundtrip lost original/overrides");
    auto oldConfig = configDirectory();
    setenv("XDG_CONFIG_HOME", (root / "second-config").c_str(), 1);
    report = importNoctaliaThemes({.source = destination / "ballpaper-themes.json"});
    check(loadWallpaperPalette(root / "custom.png")->at("colors") == custom->at("colors"),
          "Portable roundtrip changed custom colours");
    check(listNamedPalettes().size() >= originalNames.size(), "Bundle lost named themes");
    fs::remove_all(installation);
    check(loadWallpaperPalette(root / "community.png").has_value(),
          "Imported theme depends on Noctalia files");
    relocateThemeAssociations(root, root / "relocated");
    check(loadWallpaperPalette(root / "relocated/custom.png").has_value(), "Relocation lost association");
    // A daemon-side follower restores associations with no editor, no helpers, no generation setting.
    saveWallpaperPalette(image, p);
    ThemeSettings settings;
    settings.targets.clear();
    settings.followWallpaper = false;
    saveThemeSettings(settings);
    {
      ThemeFollower follower;
      follower.applied(image, 1);
      for (int i = 0; i < 200 && (!fs::exists(palettePath()) || follower.status().value("busy", false)); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      check(fs::exists(palettePath()) && read(palettePath())["colors"] == p["colors"],
            "Wallpaper following without editor failed: " + follower.status().dump());
    }
    fs::remove_all(root);
    std::cout << "Portable generation, migration, editing, import/export and following passed\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\nArtifacts: " << root << '\n';
    return 1;
  }
}
