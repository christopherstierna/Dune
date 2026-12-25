# Image · Dune Renderer

[API index](../README.md) · [Renderer guide](../../Modules/Renderer.md) · [Renderer/Photo example](../../../Examples/Renderer/Photo.cpp)

Link `Dune::Renderer` and include [`<Dune/Renderer/Image.hpp>`](../../../Include/Dune/Renderer/Image.hpp). Keep each renderer and its resources together. Window presentation runs on the main thread. Offscreen software drawing needs no display. Frame coordinates use physical pixels.

## PixelFormat

```cpp
enum class PixelFormat
```

Four-channel byte encoding. Image always exposes straight sRGB Color values. Premultiplication occurs after applying the selected transfer function.

| Enumerator | Contract |
| --- | --- |
| `Rgba8Srgb` | Straight alpha, encoded sRGB. |
| `Rgba8Linear` | Straight alpha, linear sRGB primaries. |
| `Rgba8SrgbPremultiplied` | Encoded sRGB multiplied by alpha. |
| `Rgba8LinearPremultiplied` | Linear RGB multiplied by alpha. |

## PixelOrder

```cpp
enum class PixelOrder
```

Channel order for copying pixels to or from native buffers.

`Rgba` · `Bgra`

## ImageFilter

```cpp
enum class ImageFilter
```

CPU resampling at pixel centers.

| Enumerator | Contract |
| --- | --- |
| `Nearest` | Copy the closest pixel, including RGB under zero alpha. |
| `Linear` | Bilinear sampling in premultiplied linear light. |

## FlipAxis

```cpp
enum class FlipAxis
```

Direction along which to reverse the pixels.

| Enumerator | Contract |
| --- | --- |
| `Horizontal` | Exchange left and right. |
| `Vertical` | Exchange top and bottom. |

## ImageAdjustments

```cpp
struct ImageAdjustments
```

Point adjustments on normalized, straight sRGB channels. Defaults leave pixels unchanged.

| Member | Contract |
| --- | --- |
| `float brightness{}` | Additive offset in [-1,1] after contrast. |
| `float contrast{ 1 }` | Nonnegative multiplier about 0.5. |
| `float gamma{ 1 }` | Positive divisor of the exponent. Above one lightens midtones. |

## ImageHistogram

```cpp
struct ImageHistogram
```

Counts for each original RGBA byte value, including RGB of fully transparent pixels.

| Member | Contract |
| --- | --- |
| `std::array<std::size_t, 256> red{}` | Red channel counts. |
| `std::array<std::size_t, 256> green{}` | Green channel counts. |
| `std::array<std::size_t, 256> blue{}` | Blue channel counts. |
| `std::array<std::size_t, 256> alpha{}` | Opacity counts. |

## ColorMatrix

```cpp
using ColorMatrix = std::array<std::array<float, 5>, 4>
```

Four output rows, each multiplying normalized straight RGBA followed by a constant bias.

## ImageLimits

```cpp
struct ImageLimits
```

Import budget applied before pixel allocation. Native decoder scratch memory is additional.

| Member | Contract |
| --- | --- |
| `std::size_t encodedBytes = 64 * 1024 * 1024` | Maximum file or memory input. |
| `unsigned dimension = 16384` | Maximum width and height in pixels. |
| `std::size_t pixels = 32 * 1024 * 1024` | Maximum width times height. |

## Image

Try the [headless edit](../../Modules/Renderer.md#cpu-image-processing) or [webcam filters](../../../Examples/Renderer/Webcam.hpp).

```cpp
class Image
```

Owned, tightly packed top-down RGBA8 pixels, encoded sRGB with straight alpha. Copies duplicate pixels. Mutable views expire on assignment or destruction.

| Member | Contract |
| --- | --- |
| `explicit Image(Size2u size, Color fill = Color::Transparent)` | Allocate and initialize a nonempty image. Throws for invalid dimensions or overflow. |
| `Size2u Size() const noexcept` | Physical dimensions, zero for a moved-from image. |
| `std::span<Color> Pixels() noexcept` | Row-major storage. Each row has Size().x elements. |
| `std::span<const Color> Pixels() const noexcept` | Read-only access for uploads and encoders. |
| `static std::expected<Image, Error> FromPixels(Size2u size, std::span<const std::byte> bytes, PixelFormat format = PixelFormat::Rgba8Srgb, PixelOrder order = PixelOrder::Rgba, std::size_t stride = 0)` | Convert top-down RGBA/BGRA bytes into straight sRGB. A zero stride means tightly packed rows. Input storage is borrowed only for this call. |
| `std::expected<void, Error> CopyPixels(std::span<std::byte> output, PixelFormat format = PixelFormat::Rgba8Srgb, PixelOrder order = PixelOrder::Rgba, std::size_t stride = 0) const` | Convert into a disjoint caller buffer. Stride is in bytes, zero means tightly packed. Row padding remains untouched. Invalid buffers are rejected. |
| `void ApplyColorMatrix(const ColorMatrix &matrix)` | Transform encoded straight color and alpha in place. Nonfinite entries throw before mutation. |
| `Image Blurred(float sigma) const` | Separable Gaussian blur in premultiplied linear light with clamped edges. Sigma in pixels must be in (0,32]. O(area * ceil(3 * sigma)) time and O(area) scratch. |
| `std::expected<Image, Error> Resized(Size2u target, ImageFilter filter = ImageFilter::Linear) const` | Resample with clamped edges. Output axes and area must fit default ImageLimits. These CPU edits return independent images. Empty input or invalid parameters produce InvalidArgument and oversized output produces LimitExceeded, before pixel allocation. |
| `std::expected<Image, Error> Cropped(Rectu region) const` | Copy a nonempty half-open pixel rectangle wholly inside the source, within default ImageLimits. |
| `std::expected<Image, Error> Rotated(double radians, ImageFilter filter = ImageFilter::Linear) const` | Rotate clockwise about the center. Expand to fit and sample transparent black outside. Finite angles within 1e-6 radians of a quarter-turn multiple use exact pixel copies. Output must fit default ImageLimits. |
| `std::expected<Image, Error> Flipped(FlipAxis axis) const` | Reverse rows or columns without changing pixel bytes. Requires a nonempty image within default limits. |
| `std::expected<Image, Error> Grayscale() const` | Linear sRGB luminance encoded back to gray, preserving alpha. Output uses default ImageLimits. |
| `std::expected<Image, Error> Sharpened(float amount = 1) const` | Add amount times the four-neighbor Laplacian with Convolved edge and alpha rules. Amount must be finite and in [0,8]. Output uses default ImageLimits. |
| `std::expected<Image, Error> Convolved(std::span<const float> kernel, Size2u extent) const` | Linear RGB convolution with a centered, row-major kernel. Each side must be odd in [1,15]. Coefficients must be finite and are used without normalization. Clamp at image edges. Preserve center alpha and blend each neighbor toward the center color by its transparency. Output uses default ImageLimits and constant scratch space. |
| `std::expected<Image, Error> Adjusted(ImageAdjustments adjustments) const` | Apply contrast, brightness, clamp and then pow(channel, 1/gamma). Alpha stays unchanged. All parameters must be finite and in range. Output uses default ImageLimits. |
| `ImageHistogram Histogram() const noexcept` | Count each RGBA byte independently without allocating. Empty input gives all-zero bins. |
| `std::expected<void, Error> ApplyAlphaMask(const Image &mask)` | Multiply opacity in place by the mask's alpha channel. Returns an error on a size mismatch. |
| `Color &At(Vector2u pixel)` | Checked access, throwing std::out_of_range outside the image. |
| `const Color &At(Vector2u pixel) const` | Checked read, throwing std::out_of_range outside the image. |

## ImportImage

```cpp
std::expected<Image, Error> ImportImage(std::span<const std::byte> bytes, ImageLimits limits = {})
```

Decode the first frame from a borrowed encoded buffer. No display is required.

```cpp
std::expected<Image, Error> ImportImage(std::istream &input, ImageLimits limits = {})
```

Read through EOF or one byte past the byte limit, supporting non-seekable streams.

```cpp
std::expected<Image, Error> ImportImage(const std::filesystem::path &path, ImageLimits limits = {})
```

Open and decode a binary file. See the backend matrix for available codecs.

## SavePng

```cpp
std::expected<void, Error> SavePng(const Image &image, const std::filesystem::path &path)
```

Encode to a new PNG file or replace the specified file. Uses ImageIO or stb_image_write. The stb writer allows at most 256 MiB of raw pixels and 4,194,303 pixels per row.

## SaveWebP

```cpp
std::expected<void, Error> SaveWebP(const Image &image, const std::filesystem::path &path)
```

Write a lossless WebP file preserving straight RGBA, including hidden RGB. Requires libwebp. Dimensions above 16,383 return LimitExceeded. An I/O error may leave a partial output file. Input is validated before opening the file.

## SaveQoi

```cpp
std::expected<void, Error> SaveQoi(const Image &image, const std::filesystem::path &path)
```

Stream a lossless QOI file on any backend using bounded scratch storage. Preserves all straight sRGB and alpha bytes, including RGB under zero alpha. Empty images, empty paths and embedded NULs return ErrorCode::InvalidArgument before opening the file. File errors return ErrorCode::Io. Opening truncates an existing destination, so a failed write or close may leave a partial file.
