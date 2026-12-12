// Included in Picker: all edits stay in the draft until explicitly saved/applied.
void rememberTheme(bool gesture = false) {
  if (!gesture || !themeGesture)
    themeHistory.remember(palette);
  if (gesture)
    themeGesture = true;
  paletteDraft = true;
}
std::string themeHex(const std::string &role, const std::string &variant) const {
  if (!palette.contains("colors") || !palette["colors"].contains(role))
    return "#808080";
  return palette["colors"][role][variant]["color"].get<std::string>();
}
Color themeColour(const std::string &role, const std::string &variant) const {
  auto value = themeHex(role, variant);
  auto c = rgbHex(std::stoul(value.substr(1, 6), nullptr, 16));
  if (value.size() == 9)
    c.a = std::stoul(value.substr(7, 2), nullptr, 16) / 255.F;
  return c;
}
void selectThemeRole(std::string role, std::string variant, std::vector<std::string> choices = {}) {
  selectedThemeRole = std::move(role);
  colorMode = std::move(variant);
  componentRoles = std::move(choices);
  editingRole.clear();
  if (componentRoles.size() > 1)
    contrastRole = componentRoles[1];
  status = "Selected " + selectedThemeRole + " · " + colorMode + ". Preview only until saved.";
  invalidate();
}
void desktopThemePreview(float x, float y, float width, float height) {
  rect(*root, x, y, width, height, rgbHex(0x263040), 12);
  auto wallpaper = !filtered.empty() ? items[filtered[selected]].path : palette.value("wallpaper", "");
  if (!wallpaper.empty())
    thumbnail(wallpaper, x, y, width, height, 12, 768);
  const float divider = width * themeDivider;
  for (const std::string variant : {"dark", "light"}) {
    const float start = variant == "dark" ? 0 : divider, finish = variant == "dark" ? divider : width;
    auto clip = std::make_unique<RectNode>();
    clip->setPosition(x + start, y);
    clip->setSize(finish - start, height);
    clip->setStyle({.fillMode = FillMode::None});
    clip->setClipChildren(true);
    auto body = std::make_unique<Node>();
    body->setPosition(-start, 0);
    auto &node = *body;
    clip->addChild(std::move(body));
    contentParent().addChild(std::move(clip));
    auto colour = [&](const std::string &role) { return themeColour(role, variant); };
    auto selectable = [&](float a, float b, float w, float h, std::vector<std::string> roles) {
      const float l = std::max(start, a), r = std::min(finish, a + w);
      if (r > l)
        hit(x + l, y + b, r - l, h,
            [this, roles, variant] { selectThemeRole(roles.front(), variant, roles); });
    };
    auto box = [&](float a, float b, float w, float h, const std::string &role, float radius = 6) {
      rect(node, a, b, w, h, colour(role), radius);
    };
    auto label = [&](float a, float b, std::string value, const std::string &role, float size = 12,
                     float max = 0) {
      text(node, a, b, value, size, colour(role), max ? max : width - a - 12);
    };
    box(8, 8, width - 16, 32, "surface_container", 8);
    label(20, 16, "●  Desktop", "on_surface");
    label(width - 95, 16, "12:34  ◉", "primary", 11, 82);
    selectable(8, 8, width - 16, 32, {"on_surface", "surface_container", "primary"});
    box(14, 52, 104, 48, "secondary_container");
    label(24, 59, "Weather", "on_secondary_container", 10, 90);
    label(24, 77, "18°  Clear", "on_secondary_container", 13, 90);
    selectable(14, 52, 104, 48, {"secondary_container", "on_secondary_container"});
    box(width - 150, 52, 136, 48, "surface_container_high");
    label(width - 140, 59, "Notification", "on_surface", 11, 117);
    label(width - 140, 77, "Theme saved", "on_surface_variant", 10, 117);
    selectable(width - 150, 52, 136, 48, {"on_surface", "surface_container_high", "on_surface_variant"});
    const float ax = 14, ay = 112, aw = width - 28;
    box(ax, ay, aw, 115, "outline", 8);
    box(ax + 2, ay + 2, aw - 4, 111, "surface", 6);
    box(ax + 2, ay + 2, aw - 4, 27, "primary_container", 4);
    label(ax + 12, ay + 8, "Active application", "on_primary_container", 12, aw - 30);
    selectable(ax + 2, ay + 2, aw - 4, 27, {"on_primary_container", "primary_container", "outline"});
    label(ax + 12, ay + 39, "Your workspace", "on_surface", 14, aw - 30);
    box(ax + 12, ay + 66, 100, 28, "primary");
    label(ax + 29, ay + 72, "Continue", "on_primary", 11, 80);
    selectable(ax + 12, ay + 66, 100, 28, {"primary", "on_primary"});
    box(ax + 120, ay + 66, aw - 134, 28, "error_container");
    label(ax + 130, ay + 72, "Error state", "on_error_container", 11, aw - 150);
    selectable(ax + 120, ay + 66, aw - 134, 28, {"on_error_container", "error_container", "error"});
    selectable(ax, ay + 30, aw, 31, {"on_surface", "surface", "outline"});
    box(14, 238, width - 28, 26, "outline_variant");
    box(16, 240, width - 32, 22, "surface_container_low");
    label(25, 244, "Inactive window", "on_surface_variant", 11);
    selectable(14, 238, width - 28, 26, {"on_surface_variant", "surface_container_low", "outline_variant"});
    const float ty = 276, tw = width - 28;
    box(14, ty, tw, height - ty - 12, "terminal_background", 8);
    label(24, ty + 8, "Terminal  ~", "terminal_foreground", 12);
    box(24, ty + 30, 142, 18, "terminal_selection_bg", 2);
    label(28, ty + 31, "selected text", "terminal_selection_fg", 10, 132);
    selectable(24, ty + 30, 142, 18, {"terminal_selection_fg", "terminal_selection_bg"});
    label(24, ty + 55, "$ ballpaper", "terminal_foreground", 11, 140);
    box(126, ty + 55, 9, 16, "terminal_cursor", 0);
    label(127, ty + 55, "_", "terminal_cursor_text", 10, 10);
    selectable(122, ty + 51, 24, 24, {"terminal_cursor", "terminal_cursor_text"});
    const char *names[] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};
    for (int i = 0; i < 16; ++i) {
      const float sw = (tw - 20) / 8, a = 24 + (i % 8) * sw, b = ty + 79 + (i / 8) * 22;
      const std::string role = std::string("terminal_") + (i < 8 ? "normal_" : "bright_") + names[i % 8];
      box(a, b, sw - 3, 18, role, 2);
      selectable(a, b, sw - 3, 18, {role, "terminal_background"});
    }
    selectable(14, ty, tw, 28, {"terminal_foreground", "terminal_background"});
  }
  rect(*root, x + divider - 1, y, 2, height, rgbHex(0xffffff));
  rect(*root, x + divider - 12, y + height / 2 - 19, 24, 38, rgbHex(0x20252c), 8);
  text(*root, x + divider - 8, y + height / 2 - 10, "↔", 14, rgbHex(0xffffff), 20);
  // Divider hit has priority over the component beneath it.
  const auto first = hits.size();
  hit(x + divider - 12, y, 24, height, [this, x, width] {
    sliderDrag = [this, x, width](float value) {
      themeDivider = std::clamp((value - x) / width, 0.F, 1.F);
      invalidate();
    };
    sliderDrag(px);
  });
  if (hits.size() > first)
    std::rotate(hits.begin(), hits.begin() + first, hits.end());
}
void renderThemeInspector(float x, float y, float width) {
  if (!palette["colors"].contains(selectedThemeRole))
    selectedThemeRole = palette["colors"].begin().key();
  std::vector<std::string> roles;
  for (const auto &[role, value] : palette["colors"].items())
    roles.push_back(role);
  auto index = [&](const std::string &role) {
    auto it = std::ranges::find(roles, role);
    return it == roles.end() ? 0 : int(it - roles.begin());
  };
  text(*root, x, y, "Role inspector · " + colorMode, 17, ink, width);
  dropdownButton(x, y + 30, width, roles, index(selectedThemeRole),
                 [this, roles](int i) { selectThemeRole(roles[i], colorMode); });
  if (componentRoles.size() > 1)
    dropdownButton(
        x, y + 74, width, componentRoles,
        std::max(0, int(std::ranges::find(componentRoles, selectedThemeRole) - componentRoles.begin())),
        [this](int i) {
          selectedThemeRole = componentRoles[i];
          editingRole.clear();
          invalidate();
        });
  else
    text(*root, x, y + 82, "Click preview elements to inspect their roles.", 11, muted, width);
  const auto value = themeHex(selectedThemeRole, colorMode);
  rect(*root, x, y + 120, 34, 38, themeColour(selectedThemeRole, colorMode), 6);
  button(x + 42, y + 120, width - 42, editingRole.empty() ? value : hexDraft + "│", [this] {
    editingRole = selectedThemeRole;
    hexDraft = themeHex(selectedThemeRole, colorMode);
    replaceHex = true;
    invalidate();
  });
  auto hsv = hsvFromHex(value.substr(0, 7));
  const float cy = y + 170, ch = 100;
  for (int a = 0; a < 24; ++a)
    for (int b = 0; b < 10; ++b)
      rect(*root, x + a * width / 24, cy + b * ch / 10, width / 24 + 1, ch / 10 + 1,
           rgbHex(std::stoul(hsvToHex({hsv.hue, a / 23.F, 1 - b / 9.F}).substr(1), nullptr, 16)));
  rect(*root, x + hsv.saturation * (width - 6), cy + (1 - hsv.value) * (ch - 6), 6, 6, rgbHex(0xffffff), 3);
  const float planeTop = cy - (scrollContent ? pageScroll : 0);
  hit(x, cy, width, ch, [this, x, width, planeTop, ch, hsv] {
    sliderDrag = [this, x, width, planeTop, ch, hsv](float pointer) mutable {
      rememberTheme(true);
      auto c = hsv;
      c.saturation = std::clamp((pointer - x) / width, 0.F, 1.F);
      c.value = 1 - std::clamp((py - planeTop) / ch, 0.F, 1.F);
      setPaletteRole(palette, selectedThemeRole, colorMode,
                     hsvToHex(c) + themeHex(selectedThemeRole, colorMode).substr(7));
      invalidate();
    };
    sliderDrag(px);
  });
  text(*root, x, y + 278, "Picker hue", 11, muted, width);
  slider(x, y + 295, width, hsv.hue * 360, 0, 359, 1, [this](float value) {
    rememberTheme(true);
    auto c = hsvFromHex(themeHex(selectedThemeRole, colorMode).substr(0, 7));
    c.hue = value / 360;
    setPaletteRole(palette, selectedThemeRole, colorMode,
                   hsvToHex(c) + themeHex(selectedThemeRole, colorMode).substr(7));
  });
  const std::vector<std::string> scopes{"Selected role", "Role group", "Whole palette"};
  dropdownButton(x, y + 335, width, scopes,
                 themeScope == "role"    ? 0
                 : themeScope == "group" ? 1
                                         : 2,
                 [this](int i) {
                   themeScope = i == 0 ? "role" : i == 1 ? "group" : "all";
                   invalidate();
                 });
  const std::string scope = themeScope == "all"     ? "all"
                            : themeScope == "group" ? "group:" + themeRoleGroup(selectedThemeRole)
                                                    : "role:" + selectedThemeRole;
  const auto values =
      palette["theme"]["adjustments"].value(colorMode, Json::object()).value(scope, Json::object());
  const std::array<std::string, 4> fields{"hue", "saturation", "brightness", "contrast"};
  for (int i = 0; i < 4; ++i) {
    const auto field = fields[i];
    const auto v = values.value(field, field == "hue" ? 0.F : 100.F);
    text(*root, x, y + 386 + i * 57, field + " · " + std::to_string(int(v)) + (field == "hue" ? "°" : "%"),
         12, ink, width);
    slider(
        x, y + 405 + i * 57, width, v, field == "hue" ? -180 : 0, field == "hue" ? 180 : 200, 1,
        [this, field, scope](float v) {
          rememberTheme(true);
          auto settings =
              palette["theme"]["adjustments"].value(colorMode, Json::object()).value(scope, Json::object());
          settings[field] = v;
          setThemeAdjustment(palette, colorMode, scope, settings);
        });
  }
  text(*root, x, y + 620, "Manual colours override adjustments.", 11, muted, width);
  button(x, y + 646, (width - 8) / 2, "Reset role", [this] {
    rememberTheme();
    resetThemeRole(palette, colorMode, selectedThemeRole);
    invalidate();
  });
  button(x + (width + 8) / 2, y + 646, (width - 8) / 2, "Reset adjustment", [this, scope] {
    rememberTheme();
    resetThemeAdjustments(palette, colorMode, scope);
    invalidate();
  });
  if (!palette["colors"].contains(contrastRole))
    contrastRole = "surface";
  text(*root, x, y + 700, "Contrast against", 12, muted, width);
  dropdownButton(x, y + 724, width, roles, index(contrastRole), [this, roles](int i) {
    contrastRole = roles[i];
    invalidate();
  });
  char ratio[60];
  std::snprintf(ratio, sizeof(ratio), "Contrast: %.2f : 1",
                colourContrast(themeHex(selectedThemeRole, colorMode), themeHex(contrastRole, colorMode)));
  text(*root, x, y + 776, ratio, 15, ink, width);
  button(x, y + 808, width, "Improve selected role to 4.5 : 1", [this] {
    rememberTheme();
    improveThemeContrast(palette, colorMode, selectedThemeRole, contrastRole);
    invalidate();
  });
}
void importThemeUI(ThemeImportOptions options) {
  work([this, options] {
    auto report = importNoctaliaThemes(options, &alive);
    writeState(configDirectory() / "theme-import-report.json", report);
    DeferredCall::callLater([this, report] {
      if (alive) {
        themeImportReport = report;
        namedPalettes = listNamedPalettes().get<std::vector<std::string>>();
        invalidate();
      }
    });
    return "Import: " + std::to_string(report["imported"].get<int>()) + " associations; " +
           std::to_string(report["issues"].size()) + " issues. Details: theme-import-report.json";
  });
}
void renderThemeEditor(float left, float area, float /*w*/, float h) {
  const std::vector<std::string> views{"Editor", "Generate", "Library"};
  for (int i = 0; i < 3; ++i)
    button(
        left + i * (area + 8) / 3, 126, (area - 16) / 3, views[i],
        [this, v = views[i]] {
          themeView = v;
          editingRole.clear();
          editingThemeName = false;
          themePathField.clear();
          invalidate();
        },
        themeView == views[i]);
  if (themeView == "Editor") {
    const bool wide = area >= 820;
    const float pw = wide ? area - 320 : area;
    const float iy = wide ? 234 : 688, ix = wide ? left + pw + 22 : left, iw = wide ? 298 : area;
    beginScroll(176, h - 112, iy + 875);
    if (palette.empty()) {
      text(*root, left, 190, "Generate a palette or load a theme from Library.", 15, ink, area);
      endScroll();
    } else {
      button(left, 178, 104, colorMode == "dark" ? "Edit dark" : "Edit light", [this] {
        colorMode = colorMode == "dark" ? "light" : "dark";
        editingRole.clear();
        invalidate();
      });
      button(left + 112, 178, 76, "Undo", [this] {
        if (themeHistory.undo(palette))
          paletteDraft = true;
        invalidate();
      });
      button(left + 196, 178, 76, "Redo", [this] {
        if (themeHistory.redo(palette))
          paletteDraft = true;
        invalidate();
      });
      text(*root, left, 223, "DARK", 10, muted, 50);
      text(*root, left + pw / 2 - 75, 223, "Drag divider to compare", 10, muted, 155);
      text(*root, left + pw - 40, 223, "LIGHT", 10, muted, 40);
      desktopThemePreview(left, 245, pw, 421);
      renderThemeInspector(ix, iy, iw);
      endScroll();
    }
  } else if (themeView == "Generate") {
    beginScroll(176, h - 112, 590);
    text(*root, left, 184, "Generate from the selected wallpaper", 19, ink, area);
    if (!filtered.empty()) {
      const auto &item = items[filtered[selected]];
      thumbnail(item.path, left, 222, area, 175, 8, 768);
      text(*root, left, 407, item.name, 13, ink, area);
    }
    auto choices = generationSchemes();
    choices.insert(choices.end(), {"comfort", "classic", "neon", "monochrome"});
    auto at = std::ranges::find(choices, scheme);
    dropdownButton(left, 440, area, choices, at == choices.end() ? 0 : int(at - choices.begin()),
                   [this, choices](int i) {
                     scheme = choices[i];
                     invalidate();
                   });
    button(
        left, 490, area, themeJob ? "Restart generation" : "Generate palette", [this] { generateColors(); },
        true);
    text(*root, left, 545, "Ten native schemes · comfort/classic/neon/monochrome use optional Hellwal.", 11,
         muted, area);
    text(*root, left, 567, "Regeneration keeps adjustments and overrides for this wallpaper.", 11, muted,
         area);
    endScroll();
  } else {
    beginScroll(176, h - 112, 1100 + themeImportReport.value("issues", Json::array()).size() * 68);
    text(*root, left, 184, "Saved themes", 20, ink, area);
    std::vector<std::string> names{"Load a saved theme…"};
    names.insert(names.end(), namedPalettes.begin(), namedPalettes.end());
    dropdownButton(left, 220, area, names, 0, [this](int i) {
      if (i)
        try {
          rememberTheme();
          palette = loadNamedPalette(namedPalettes[i - 1]);
          status = "Theme loaded into draft. Undo restores the previous draft.";
          invalidate();
        } catch (const std::exception &e) {
          status = e.what();
        }
    });
    auto builtins = builtinThemeNames();
    builtins.insert(builtins.begin(), "Load a built-in theme…");
    dropdownButton(left, 268, area, builtins, 0, [this, builtins](int i) {
      if (i) {
        rememberTheme();
        palette = builtinTheme(builtins[i]);
        invalidate();
      }
    });
    button(left, 316, area - 100, themeName + (editingThemeName ? "│" : ""), [this] {
      editingThemeName = true;
      replaceInput = true;
      editingRole.clear();
      invalidate();
    });
    button(left + area - 92, 316, 92, "Save named", [this] {
      try {
        if (palette.empty())
          throw std::runtime_error("Load or generate a theme first");
        saveNamedPalette(themeName, palette);
        namedPalettes = listNamedPalettes().get<std::vector<std::string>>();
        editingThemeName = false;
        status = "Saved: " + themeName;
      } catch (const std::exception &e) {
        status = e.what();
      }
      invalidate();
    });
    button(left, 366, area, "Associate with selected wallpaper", [this] {
      try {
        if (palette.empty() || filtered.empty())
          throw std::runtime_error("Choose a wallpaper and theme first");
        auto path = items[filtered[selected]].path;
        if (!fs::exists(path))
          throw std::runtime_error("Download or apply this wallpaper first");
        rememberTheme();
        palette["wallpaper"] = path;
        saveWallpaperPalette(path, palette);
        status = "Association saved. Applying this wallpaper restores its theme.";
      } catch (const std::exception &e) {
        status = e.what();
      }
      invalidate();
    });
    text(*root, left, 425, "Noctalia import / export", 19, ink, area);
    text(*root, left, 455, "One-time copies. No running Noctalia required.", 12, muted, area);
    button(left, 485, area, "Import installed Noctalia configuration", [this] { importThemeUI({}); });
    button(left, 533, (area - 8) / 2, "Import directory…", [this] {
      choose("Import Noctalia configuration or theme bundle", true, false,
             [this](const auto &paths) { importThemeUI({.source = paths.front()}); });
    });
    button(left + (area + 8) / 2, 533, (area - 8) / 2, "Import bundle file…", [this] {
      choose(
          "Import theme bundle", false, false,
          [this](const auto &paths) { importThemeUI({.source = paths.front()}); }, FileKind::ThemeBundle);
    });
    button(left, 581, area, "Export themes to directory…", [this] {
      choose("Export portable themes and Noctalia palettes", true, false, [this](const auto &paths) {
        const auto path = paths.front();
        work([this, path] {
          auto report = exportNoctaliaThemes(path, &alive);
          writeState(path / "export-report.json", report);
          return "Exported to " + path.string() + " · " + std::to_string(report["issues"].size()) +
                 " issues (export-report.json)";
        });
      });
    });
    button(left, 629, area, "Relocate imported wallpaper folder…", [this] {
      choose("Choose the old wallpaper folder", true, false, [this](const auto &old) {
        const auto from = old.front();
        choose("Choose the new wallpaper folder", true, false, [this, from](const auto &next) {
          const auto to = next.front();
          work([from, to] {
            return "Relocated " + std::to_string(relocateThemeAssociations(from, to).size()) +
                   " associations.";
          });
        });
      });
    });
    paragraph(left, 686,
              "Missing assets and conflicts are retained and reported. Export preserves all roles in the "
              "portable bundle; Noctalia derives some shell roles from its fixed palette inputs.",
              area, 12, 4);
    if (!palette.empty()) {
      text(*root, left, 780, "Apply policy (independent of preview)", 12, muted, area);
      const std::vector<std::string> modes{"dark", "light", "auto"};
      const auto policy = palette["theme"].value("mode_policy", "dark");
      auto at = std::ranges::find(modes, policy);
      dropdownButton(left, 806, area, modes, int(at - modes.begin()), [this, modes](int i) {
        rememberTheme();
        setThemePolicy(palette, modes[i]);
        invalidate();
      });
    }
    text(*root, left, 864, "Relocate missing folders (absolute paths)", 12, muted, area);
    button(left, 892, area,
           relocationFrom.empty() ? "Old folder path…"
                                  : relocationFrom + (themePathField == "from" ? "│" : ""),
           [this] {
             themePathField = "from";
             replaceInput = true;
             editingThemeName = false;
             editingRole.clear();
             invalidate();
           });
    button(left, 938, area,
           relocationTo.empty() ? "New folder path…" : relocationTo + (themePathField == "to" ? "│" : ""),
           [this] {
             themePathField = "to";
             replaceInput = true;
             editingThemeName = false;
             editingRole.clear();
             invalidate();
           });
    button(left, 984, area, "Relocate associations", [this] {
      const auto from = relocationFrom, to = relocationTo;
      if (from.empty() || to.empty()) {
        status = "Enter both folder paths.";
        invalidate();
        return;
      }
      work([from, to] {
        return "Relocated " + std::to_string(relocateThemeAssociations(from, to).size()) + " associations.";
      });
    });
    float reportY = 1040;
    for (const auto &issue : themeImportReport.value("issues", Json::array())) {
      paragraph(left, reportY, issue.get<std::string>(), area, 12, 3);
      reportY += 68;
    }
    endScroll();
  }
  text(*root, left, h - 96, status, 12, muted, area);
  button(left, h - 60, (area - 8) / 2, "Save palette", [this] { saveColors(false); });
  button(
      left + (area + 8) / 2, h - 60, (area - 8) / 2, "Application targets",
      [this] {
        themeTargetsPage = true;
        editingRole.clear();
        invalidate();
      },
      true);
}
