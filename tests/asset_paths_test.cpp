#include "asset_paths.h"
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
namespace fs = std::filesystem;
int main() {
  char pattern[] = "/tmp/ballpaper-assets-XXXXXX";
  const fs::path root = mkdtemp(pattern);
  try {
    auto put = [](const fs::path &p) {
      fs::create_directories(p.parent_path());
      std::ofstream(p) << "fixture";
    };
    const fs::path source = root / "source", build = root / "outside/nested/build",
                   installed = root / "prefix/share/ballpaper";
    const fs::path name = "transitions/studio/environment.rgba";
    put(source / "meson.build");
    put(source / "data" / name);
    put(source / "vendor/noctalia-ui/assets/fonts/noctalia-tabler.ttf");
    put(build / "build.ninja");
    auto check = [](bool okay) {
      if (!okay)
        throw std::runtime_error("Asset resolution failed");
    };
    check(resolveBallpaperAsset(name, source / "build/parity/deep/ballpaper", installed) ==
          source / "data" / name);
    check(resolveBallpaperAsset("assets/fonts/noctalia-tabler.ttf", source / "build/parity/ballpaper",
                                installed) == source / "vendor/noctalia-ui/assets/fonts/noctalia-tabler.ttf");
    check(resolveBallpaperAsset(name, build / "ballpaper", installed, source, build) ==
          source / "data" / name);
    put(installed / name);
    check(resolveBallpaperAsset(name, root / "prefix/bin/ballpaper", installed, source, build) ==
          installed / name);
    fs::remove_all(root);
    std::cout << "Nested, out-of-tree and installed asset paths passed\n";
    return 0;
  } catch (const std::exception &e) {
    fs::remove_all(root);
    std::cerr << e.what() << '\n';
    return 1;
  }
}
