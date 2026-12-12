#!/bin/sh
set -eu
# Run from the repository root inside nix develop. Supply an upstream checkout
# or place it at build/noctalia-upstream; this script never fetches dependencies.
ref=${1:-build/noctalia-upstream}
test "$(git -C "$ref" rev-parse HEAD)" = e5c771ee5f3956628a093ed2b9e2f89224aded33
# pkg-config deliberately emits separate compiler/linker arguments.
# shellcheck disable=SC2046
c++ -std=c++23 -O1 -I"$ref/src" -I"$ref/lib" -I"$ref/third_party/material_color_utilities" -Ivendor/noctalia-theme $(pkg-config --cflags nlohmann_json) tests/theme_reference.cpp "$ref/src/theme/scheme.cpp" "$ref/src/theme/color.cpp" "$ref/src/theme/contrast.cpp" "$ref/src/theme/image_loader.cpp" "$ref/src/theme/palette_generator.cpp" "$ref/src/theme/m3_schemes.cpp" "$ref/src/theme/custom_schemes.cpp" "$ref/src/theme/fixed_palette.cpp" "$ref/src/theme/json_output.cpp" build/parity/vendor/noctalia-theme/libbundled-noctalia-theme.a build/parity/vendor/noctalia-theme/libbundled-material-colors.a $(pkg-config --libs libwebp libwebpdemux) -o build/theme-reference
