#pragma once

#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <istream>
#include <span>
#include <vector>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Error.hpp>
#include <Dune/Core/Geometry.hpp>
#include <Dune/Renderer/Export.hpp>

namespace dune {
/// @addtogroup Renderer
/// @{

/// Four-channel byte encoding. Image always exposes straight sRGB Color values.
/// Premultiplication occurs after applying the selected transfer function.
enum class PixelFormat {
  Rgba8Srgb,               ///< Straight alpha, encoded sRGB.
  Rgba8Linear,             ///< Straight alpha, linear sRGB primaries.
  Rgba8SrgbPremultiplied,  ///< Encoded sRGB multiplied by alpha.
  Rgba8LinearPremultiplied ///< Linear RGB multiplied by alpha.
};

/// Channel order for copying pixels to or from native buffers.
enum class PixelOrder { Rgba, Bgra };

/// Four output rows, each multiplying normalized straight RGBA followed by a constant bias.
using ColorMatrix = std::array<std::array<float, 5>, 4>;

/// Import budget applied before pixel allocation. Native decoder scratch memory is additional.
struct ImageLimits {
  std::size_t encodedBytes = 64 * 1024 * 1024; ///< Maximum file or memory input.
  unsigned dimension = 16384;                  ///< Maximum width and height in pixels.
  std::size_t pixels = 32 * 1024 * 1024;       ///< Maximum width times height.
};

/// Owned, tightly packed top-down RGBA8 pixels, encoded sRGB with straight alpha.
/// Copies duplicate pixels. Mutable views expire on assignment or destruction.
class DUNE_RENDERER_API Image {
public:
  /// Allocate and initialize a nonempty image. Throws for invalid dimensions or overflow.
  explicit Image(Size2u size, Color fill = Color::Transparent);
  /// Physical dimensions, zero for a moved-from image.
  [[nodiscard]] Size2u Size() const noexcept;
  /// Row-major storage. Each row has Size().x elements.
  [[nodiscard]] std::span<Color> Pixels() noexcept;
  /// Read-only access for uploads and encoders.
  [[nodiscard]] std::span<const Color> Pixels() const noexcept;
  /// Convert top-down RGBA/BGRA bytes into straight sRGB. A zero stride means
  /// tightly packed rows. Input storage is borrowed only for this call.
  [[nodiscard]] static std::expected<Image, Error> FromPixels(Size2u size, std::span<const std::byte> bytes,
                                                              PixelFormat format = PixelFormat::Rgba8Srgb,
                                                              PixelOrder order = PixelOrder::Rgba,
                                                              std::size_t stride = 0);
  /// Convert into a disjoint caller buffer. Stride is in bytes, zero means
  /// tightly packed. Row padding remains untouched. Invalid buffers are rejected.
  [[nodiscard]] std::expected<void, Error> CopyPixels(std::span<std::byte> output,
                                                      PixelFormat format = PixelFormat::Rgba8Srgb,
                                                      PixelOrder order = PixelOrder::Rgba,
                                                      std::size_t stride = 0) const;
  /// Transform encoded straight color and alpha in place. Nonfinite entries throw before mutation.
  void ApplyColorMatrix(const ColorMatrix &matrix);
  /// Separable Gaussian blur in premultiplied linear light with clamped edges.
  /// Sigma in pixels must be in (0,32]. O(area * ceil(3 * sigma)) time and O(area) scratch.
  [[nodiscard]] Image Blurred(float sigma) const;
  /// Multiply opacity in place by the mask's alpha channel. Returns an error on a size mismatch.
  [[nodiscard]] std::expected<void, Error> ApplyAlphaMask(const Image &mask);
  /// Checked access, throwing std::out_of_range outside the image.
  [[nodiscard]] Color &At(Vector2u pixel);
  /// Checked read, throwing std::out_of_range outside the image.
  [[nodiscard]] const Color &At(Vector2u pixel) const;

private:
  Size2u size;
  std::vector<Color> pixels;
};

/// Decode the first frame from a borrowed encoded buffer. No display is required.
[[nodiscard]] DUNE_RENDERER_API std::expected<Image, Error> ImportImage(std::span<const std::byte> bytes,
                                                                        ImageLimits limits = {});
/// Read through EOF or one byte past the byte limit, supporting non-seekable streams.
[[nodiscard]] DUNE_RENDERER_API std::expected<Image, Error> ImportImage(std::istream &input,
                                                                        ImageLimits limits = {});
/// Open and decode a binary file. See the backend matrix for available codecs.
[[nodiscard]] DUNE_RENDERER_API std::expected<Image, Error> ImportImage(const std::filesystem::path &path,
                                                                        ImageLimits limits = {});
/// Encode to a new PNG file or replace the specified file. Uses ImageIO or stb_image_write.
/// The stb writer allows at most 256 MiB of raw pixels and 4,194,303 pixels per row.
[[nodiscard]] DUNE_RENDERER_API std::expected<void, Error> SavePng(const Image &image,
                                                                   const std::filesystem::path &path);
/// Write a lossless WebP file preserving straight RGBA, including hidden RGB.
/// Requires libwebp. Dimensions above 16,383 return LimitExceeded. An I/O error
/// may leave a partial output file. Input is validated before opening the file.
[[nodiscard]] DUNE_RENDERER_API std::expected<void, Error> SaveWebP(const Image &image,
                                                                    const std::filesystem::path &path);
/// Stream a lossless QOI file on any backend using bounded scratch storage.
/// Preserves all straight sRGB and alpha bytes, including RGB under zero alpha.
/// Empty images, empty paths and embedded NULs return ErrorCode::InvalidArgument
/// before opening the file. File errors return ErrorCode::Io. Opening truncates
/// an existing destination, so a failed write or close may leave a partial file.
[[nodiscard]] DUNE_RENDERER_API std::expected<void, Error> SaveQoi(const Image &image,
                                                                   const std::filesystem::path &path);
/// @}
} // namespace dune
