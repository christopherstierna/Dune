#include "Internal.hpp"

#include <cstring>
#include <limits>
#include <memory>

#ifdef DUNE_RENDERER_STB
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#include <stb_image.h>
#endif

namespace dune::detail {
std::expected<Image, Error> DecodeStb(std::span<const std::byte> bytes, ImageLimits limits) {
  if (bytes.size() > std::numeric_limits<int>::max()) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Input exceeds stb decoder limit" });
  }

  const auto *buffer = reinterpret_cast<const stbi_uc *>(bytes.data());
  const int count = static_cast<int>(bytes.size());
  int width{}, height{};
  if (stbi_info_from_memory(buffer, count, &width, &height, nullptr) && width > 0 && height > 0) {
    const Size2u size{ static_cast<unsigned>(width), static_cast<unsigned>(height) };
    if (!FitsImageLimits(size, limits)) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Decoded image exceeds pixel limits" });
    }

    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> decoded(
        stbi_load_from_memory(buffer, count, &width, &height, nullptr, 4), &stbi_image_free);
    if (!decoded || width != static_cast<int>(size.x) || height != static_cast<int>(size.y)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "stb could not decode the image" });
    }

    Image image{ size };
    std::memcpy(image.Pixels().data(), decoded.get(), image.Pixels().size_bytes());
    return image;
  }
  return std::unexpected(Error{ ErrorCode::InvalidData, "Unrecognized image header" });
}
} // namespace dune::detail
