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

/// CPU resampling at pixel centers.
enum class ImageFilter {
  Nearest, ///< Copy the closest pixel, including RGB under zero alpha.
  Linear   ///< Bilinear sampling in premultiplied linear light.
};

/// Direction along which to reverse the pixels.
enum class FlipAxis {
  Horizontal, ///< Exchange left and right.
  Vertical    ///< Exchange top and bottom.
};

/// Point adjustments on normalized, straight sRGB channels. Defaults leave pixels unchanged.
struct ImageAdjustments {
  float brightness{};  ///< Additive offset in [-1,1] after contrast.
  float contrast{ 1 }; ///< Nonnegative multiplier about 0.5.
  float gamma{ 1 };    ///< Positive divisor of the exponent. Above one lightens midtones.
};

/// Counts for each original RGBA byte value, including RGB of fully transparent pixels.
struct ImageHistogram {
  std::array<std::size_t, 256> red{};   ///< Red channel counts.
  std::array<std::size_t, 256> green{}; ///< Green channel counts.
  std::array<std::size_t, 256> blue{};  ///< Blue channel counts.
  std::array<std::size_t, 256> alpha{}; ///< Opacity counts.
};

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
  /// Resample with clamped edges. Output axes and area must fit default ImageLimits.
  /// These CPU edits return independent images. Empty input or invalid parameters produce
  /// InvalidArgument and oversized output produces LimitExceeded, before pixel allocation.
  [[nodiscard]] std::expected<Image, Error> Resized(Size2u target,
                                                    ImageFilter filter = ImageFilter::Linear) const;
  /// Copy a nonempty half-open pixel rectangle wholly inside the source, within default ImageLimits.
  [[nodiscard]] std::expected<Image, Error> Cropped(Rectu region) const;
  /// Rotate clockwise about the center. Expand to fit and sample transparent black outside.
  /// Finite angles within 1e-6 radians of a quarter-turn multiple use exact pixel copies.
  /// Output must fit default ImageLimits.
  [[nodiscard]] std::expected<Image, Error> Rotated(double radians,
                                                    ImageFilter filter = ImageFilter::Linear) const;
  /// Reverse rows or columns without changing pixel bytes. Requires a nonempty image within default limits.
  [[nodiscard]] std::expected<Image, Error> Flipped(FlipAxis axis) const;
  /// Linear sRGB luminance encoded back to gray, preserving alpha. Output uses default ImageLimits.
  [[nodiscard]] std::expected<Image, Error> Grayscale() const;
  /// Add amount times the four-neighbor Laplacian with Convolved edge and alpha rules.
  /// Amount must be finite and in [0,8]. Output uses default ImageLimits.
  [[nodiscard]] std::expected<Image, Error> Sharpened(float amount = 1) const;
  /// Linear RGB convolution with a centered, row-major kernel. Each side must be odd in [1,15].
  /// Coefficients must be finite and are used without normalization. Clamp at image edges.
  /// Preserve center alpha and blend each neighbor toward the center color by its transparency.
  /// Output uses default ImageLimits and constant scratch space.
  [[nodiscard]] std::expected<Image, Error> Convolved(std::span<const float> kernel, Size2u extent) const;
  /// Apply contrast, brightness, clamp and then pow(channel, 1/gamma). Alpha stays unchanged.
  /// All parameters must be finite and in range. Output uses default ImageLimits.
  [[nodiscard]] std::expected<Image, Error> Adjusted(ImageAdjustments adjustments) const;
  /// Count each RGBA byte independently without allocating. Empty input gives all-zero bins.
  [[nodiscard]] ImageHistogram Histogram() const noexcept;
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
