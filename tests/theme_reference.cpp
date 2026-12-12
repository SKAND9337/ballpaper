// Verification-only harness for an independent build of the pinned, unmodified
// upstream generation and resize sources. Not linked into Ballpaper.
#include "theme/image_loader.h"
#include "theme/palette_generator.h"
#include "theme/scheme.h"
#include "theme/json_output.h"
#include "render/core/image_decoder.h"
#include "theme/raster.h"
#include <iostream>
std::expected<DecodedRasterImage, std::string> decodeRasterImage(const uint8_t *data, size_t size, size_t) {
  auto decoded = noctalia::theme::decodeThemeRasterImage(data, size);
  if (!decoded)
    return std::unexpected(decoded.error());
  return DecodedRasterImage{std::move(decoded->pixels), decoded->width, decoded->height};
}
int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  auto scheme = noctalia::theme::schemeFromString(argv[2]);
  if (!scheme)
    return 3;
  auto image = noctalia::theme::loadAndResize(argv[1], *scheme);
  if (!image) {
    std::cerr << image.error();
    return 4;
  }
  auto generated = noctalia::theme::generate(image->rgb, *scheme);
  if (!generated)
    return 5;
  std::cout << noctalia::theme::toJson(*generated, *scheme, noctalia::theme::Variant::Both);
}
