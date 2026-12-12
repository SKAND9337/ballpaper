// Extracted codec paths from the pinned Noctalia source; see UPSTREAM.json.
#include "theme/raster.h"
#include "render/core/image_orientation.h"
#include <cstring>
#include <webp/decode.h>
#include <webp/demux.h>
#define WUFFS_IMPLEMENTATION
#include "wuffs-v0.4.c"
namespace noctalia::theme {
namespace {
bool exceedsMaxPixels(std::uint64_t w,std::uint64_t h,std::size_t n){return !w || !h || w>n/h;}
    class RgbaDecodeCallbacks final : public wuffs_aux::DecodeImageCallbacks {
    public:
      explicit RgbaDecodeCallbacks(std::size_t maxPixels) : m_maxPixels(maxPixels) {}

      wuffs_base__pixel_format SelectPixfmt(const wuffs_base__image_config& imageConfig) override {
        (void)imageConfig;
        return wuffs_base__make_pixel_format(WUFFS_BASE__PIXEL_FORMAT__RGBA_NONPREMUL);
      }

      AllocPixbufResult
      AllocPixbuf(const wuffs_base__image_config& imageConfig, bool allowUninitializedMemory) override {
        if (exceedsMaxPixels(imageConfig.pixcfg.width(), imageConfig.pixcfg.height(), m_maxPixels)) {
          return AllocPixbufResult("image dimensions exceed limit");
        }
        return DecodeImageCallbacks::AllocPixbuf(imageConfig, allowUninitializedMemory);
      }

    private:
      std::size_t m_maxPixels;
    };


    bool isWebP(const std::uint8_t* data, std::size_t size) {
      return size >= 12
          && data[0] == 'R'
          && data[1] == 'I'
          && data[2] == 'F'
          && data[3] == 'F'
          && data[8] == 'W'
          && data[9] == 'E'
          && data[10] == 'B'
          && data[11] == 'P';
    }
    std::expected<DecodedRasterImage, std::string> decodeWebPFirstFrame(const std::uint8_t* data, std::size_t size) {
      WebPAnimDecoderOptions options;
      if (!WebPAnimDecoderOptionsInit(&options)) {
        return std::unexpected("libwebp: failed to init animation decoder");
      }
      options.color_mode = MODE_RGBA;

      const WebPData webpData{.bytes = data, .size = size};
      WebPAnimDecoder* decoder = WebPAnimDecoderNew(&webpData, &options);
      if (decoder == nullptr) {
        return std::unexpected("libwebp: failed to open WebP animation");
      }

      WebPAnimInfo info;
      std::uint8_t* frame = nullptr;
      int timestamp = 0;
      if (!WebPAnimDecoderGetInfo(decoder, &info) || !WebPAnimDecoderGetNext(decoder, &frame, &timestamp)) {
        WebPAnimDecoderDelete(decoder);
        return std::unexpected("libwebp: failed to decode first WebP animation frame");
      }

      // The frame buffer belongs to the decoder and holds one tightly packed RGBA canvas.
      DecodedRasterImage decoded;
      decoded.width = static_cast<int>(info.canvas_width);
      decoded.height = static_cast<int>(info.canvas_height);
      const std::size_t bytes = static_cast<std::size_t>(info.canvas_width) * info.canvas_height * 4;
      decoded.pixels.assign(frame, frame + bytes);
      WebPAnimDecoderDelete(decoder);
      return decoded;
    }
    std::expected<DecodedRasterImage, std::string>
    decodeWebP(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) {
      WebPBitstreamFeatures features;
      if (WebPGetFeatures(data, size, &features) != VP8_STATUS_OK) {
        return std::unexpected("libwebp: failed to read WebP header");
      }
      if (exceedsMaxPixels(
              static_cast<std::uint64_t>(features.width), static_cast<std::uint64_t>(features.height), maxPixels
          )) {
        return std::unexpected("libwebp: image dimensions exceed limit");
      }
      if (features.has_animation) {
        return decodeWebPFirstFrame(data, size);
      }

      int width = 0, height = 0;
      std::uint8_t* rgba = WebPDecodeRGBA(data, size, &width, &height);
      if (rgba == nullptr) {
        return std::unexpected("libwebp: failed to decode WebP image");
      }

      DecodedRasterImage decoded;
      decoded.width = width;
      decoded.height = height;
      const std::size_t bytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
      decoded.pixels.resize(bytes);
      std::memcpy(decoded.pixels.data(), rgba, bytes);
      WebPFree(rgba);
      return decoded;
    }
    std::expected<DecodedRasterImage, std::string>
    decodeWuffs(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) {
      auto input = wuffs_aux::sync_io::MemoryInput(data, size);
      auto callbacks = RgbaDecodeCallbacks(maxPixels);
      auto result = wuffs_aux::DecodeImage(callbacks, input);
      if (!result.error_message.empty()) {
        return std::unexpected(result.error_message);
      }

      auto plane = result.pixbuf.plane(0);
      if ((plane.ptr == nullptr) || (plane.width == 0) || (plane.height == 0)) {
        return std::unexpected("decoded image has no pixel data");
      }

      DecodedRasterImage decoded;
      decoded.width = static_cast<int>(result.pixbuf.pixcfg.width());
      decoded.height = static_cast<int>(result.pixbuf.pixcfg.height());
      decoded.pixels.resize(plane.width * plane.height);
      std::memcpy(decoded.pixels.data(), plane.ptr, decoded.pixels.size());
      return decoded;
    }
}
std::expected<DecodedRasterImage,std::string> decodeThemeRasterImage(const std::uint8_t* data,std::size_t size) {
 if(!data || !size)return std::unexpected("Empty image");
 auto decoded=isWebP(data,size)?decodeWebP(data,size,64*1024*1024):decodeWuffs(data,size,64*1024*1024);
 if(decoded)applyImageOrientation(decoded->pixels,decoded->width,decoded->height,exifOrientation(data,size));
 return decoded;
}
}
