#pragma once
#include <cstdint>
#include <cstddef>
#include <expected>
#include <string>
#include <vector>
namespace noctalia::theme {
struct DecodedRasterImage { std::vector<std::uint8_t> pixels; int width=0,height=0; };
std::expected<DecodedRasterImage,std::string> decodeThemeRasterImage(const std::uint8_t*,std::size_t);
}
