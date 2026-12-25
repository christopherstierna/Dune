#include "Internal.hpp"

#include <cstring>
#include <fstream>
#include <memory>
#include <utility>
#include <webp/decode.h>
#include <webp/demux.h>
#include <webp/encode.h>

namespace dune::detail {
std::expected<Image, Error> DecodeWebP(std::span<const std::byte> bytes, ImageLimits limits) {
  const WebPData data{ reinterpret_cast<const std::uint8_t *>(bytes.data()), bytes.size() };
  // The decoder also accepts raw VP8 packets. ImportImage only dispatches RIFF WebP.
  std::uint32_t length{};
  for (unsigned i = 0; i < 4; ++i) {
    length |= static_cast<std::uint32_t>(data.bytes[4 + i]) << (8 * i);
  }
  WebPBitstreamFeatures features{};
  if (length != bytes.size() - 8 || WebPGetFeatures(data.bytes, data.size, &features) != VP8_STATUS_OK ||
      features.width <= 0 || features.height <= 0) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid WebP container or frame header" });
  }
  const Size2u size{ static_cast<unsigned>(features.width), static_cast<unsigned>(features.height) };
  if (!FitsImageLimits(size, limits)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Decoded WebP exceeds pixel limits" });
  }
  if (features.has_animation) {
    // Frame zero may cover just a subrectangle. Use the decoder's composited canvas.
    std::unique_ptr<WebPAnimDecoder, decltype(&WebPAnimDecoderDelete)> decoder{
      WebPAnimDecoderNew(&data, nullptr), WebPAnimDecoderDelete
    };
    WebPAnimInfo info{};
    std::uint8_t *rgba{};
    int timestamp{};
    if (!decoder || !WebPAnimDecoderGetInfo(decoder.get(), &info) || info.canvas_width != size.x ||
        info.canvas_height != size.y || !WebPAnimDecoderGetNext(decoder.get(), &rgba, &timestamp) || !rgba) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid first WebP animation frame" });
    }
    Image image{ size };
    std::memcpy(image.Pixels().data(), rgba, image.Pixels().size_bytes());
    return image;
  }
  Image image{ size };
  if (!WebPDecodeRGBAInto(data.bytes, data.size, reinterpret_cast<std::uint8_t *>(image.Pixels().data()),
                          image.Pixels().size_bytes(), features.width * 4)) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid WebP payload" });
  }
  return image;
}

std::expected<void, Error> EncodeWebP(const Image &image, const std::filesystem::path &path) {
  if (image.Size().x > WEBP_MAX_DIMENSION || image.Size().y > WEBP_MAX_DIMENSION) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "WebP dimensions exceed 16,383" });
  }
  WebPPicture picture{};
  WebPConfig config{};
  if (!WebPConfigInit(&config) || !WebPPictureInit(&picture)) {
    return std::unexpected(Error{ ErrorCode::Platform, "Incompatible WebP encoder" });
  }
  config.lossless = 1;
  config.exact = 1;
  picture.width = static_cast<int>(image.Size().x);
  picture.height = static_cast<int>(image.Size().y);
  picture.use_argb = 1;
  WebPMemoryWriter writer{};
  WebPMemoryWriterInit(&writer);
  const std::unique_ptr<WebPMemoryWriter, decltype(&WebPMemoryWriterClear)> cleanup{ &writer,
                                                                                     WebPMemoryWriterClear };
  picture.writer = WebPMemoryWrite;
  picture.custom_ptr = &writer;
  const bool success =
      WebPPictureImportRGBA(&picture, reinterpret_cast<const std::uint8_t *>(image.Pixels().data()),
                            picture.width * 4) &&
      WebPEncode(&config, &picture);
  WebPPictureFree(&picture);
  if (!success || !std::in_range<std::streamsize>(writer.size)) {
    return std::unexpected(Error{ ErrorCode::Platform, "WebP encoding failed" });
  }
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char *>(writer.mem), static_cast<std::streamsize>(writer.size));
  output.close();
  if (!output) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot write WebP file" });
  }
  return {};
}
} // namespace dune::detail
