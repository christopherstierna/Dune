#pragma once

#include <compare>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Dune/Renderer/Image.hpp>

namespace dune {
class Window;
namespace detail {
struct TextEngine;
}
/// @addtogroup Renderer
/// @{

/// Paragraph alignment within the available line width.
enum class TextAlignment {
  Left,   ///< Align to the leading x edge.
  Center, ///< Center the line.
  Right   ///< Align to the trailing x edge.
};

/// Placement of a whole paragraph inside a fixed-height layout.
enum class VerticalTextAlignment {
  Top,    ///< All extra space below the text.
  Center, ///< Split extra space, leaving an odd pixel below the text.
  Bottom  ///< All extra space above the text.
};

/// Typographic distances of the selected primary font in physical pixels.
/// Fallback glyphs may extend beyond these distances.
struct FontMetrics {
  float ascent;    ///< Distance above the baseline.
  float descent;   ///< Distance below the baseline.
  float leading;   ///< Suggested line gap, excluding TextStyle::lineSpacing.
  float capHeight; ///< Height of capital letters, zero when unavailable.
  float xHeight;   ///< Height of a lowercase x, zero when unavailable.
};

/// A four-byte OpenType axis tag, such as "wght", and an absolute design coordinate.
struct FontVariation {
  std::string_view tag; ///< Four printable ASCII bytes. Borrowed only for LayoutText.
  float value;          ///< Finite value within the selected face's range.
};

/// An available variation axis of the primary font.
struct FontAxis {
  std::array<char, 4> tag; ///< OpenType tag in reading order.
  float minimum;           ///< Smallest supported coordinate.
  float defaultValue;      ///< Default design coordinate.
  float maximum;           ///< Largest supported coordinate.
  /// Borrow the tag for a FontVariation or comparison.
  [[nodiscard]] std::string_view Tag() const noexcept {
    return { tag.data(), tag.size() };
  }
};

/// One shaped glyph in visual run order. Positions are in y-down layout pixels.
struct GlyphMetrics {
  unsigned id;         ///< Native glyph number, local to the selected face.
  unsigned face;       ///< Layout-local font index, including fallback.
  std::size_t cluster; ///< UTF-16 offset of the source cluster, possibly shared between glyphs.
  unsigned line;       ///< Zero-based visual line index.
  Vector2f position;   ///< Baseline origin after kerning, offsets and alignment.
  Vector2f advance;    ///< Pen displacement in pixels.
  Rectf ink;           ///< Unrounded ink bounds relative to position. May be empty for spaces.
};

/// Optional CPU effects, clipped to the layout box. Leave room using alignment and fixed dimensions.
struct TextEffects {
  unsigned outlineWidth{};           ///< Circular coverage dilation in pixels, up to 32. Zero disables it.
  Color outlineColor = Color::Black; ///< Outline tint, behind the original glyphs.
  Vector2i shadowOffset{};           ///< Integer pixel displacement of the shadow.
  float shadowBlur{};                ///< Gaussian sigma in [0,32]. Zero gives a hard shadow.
  Color shadowColor = Color::Transparent; ///< Transparent disables the shadow.
};

/// One installed face. Names are owned UTF-8 strings specific to this host and text backend.
struct SystemFont {
  std::string family; ///< Pass to TextStyle::fontName.
  std::string style;  ///< Pass to TextStyle::fontFace, for example "Bold Italic".
  /// Compare by family, then style, in UTF-8 byte order.
  auto operator<=>(const SystemFont &) const = default;
};

/// Take a sorted, duplicate-free snapshot without opening a window. An empty
/// result means no named faces were found. Reports Unsupported without a text
/// backend and LimitExceeded above 65,536 faces or 16 MiB of name data.
[[nodiscard]] DUNE_RENDERER_API std::expected<std::vector<SystemFont>, Error> SystemFonts();

/// Search a snapshot, ignoring ASCII case. An empty style prefers Regular,
/// Normal, Book or Roman, then the first face in the family. Returns a copy
/// of the match or nullopt. Does not consult the OS or substitute families.
[[nodiscard]] DUNE_RENDERER_API std::optional<SystemFont>
FindSystemFont(std::span<const SystemFont> fonts, std::string_view family, std::string_view style = {});

/// Show a modal family and face picker on macOS and Windows. Call on the
/// main thread with a live window and keep it open until the dialog closes.
/// Returns nullopt on cancellation, Unsupported where no dialog is available.
/// Choose the layout size independently with TextStyle::pixelSize.
[[nodiscard]] DUNE_RENDERER_API std::expected<std::optional<SystemFont>, Error> PickFont(const Window &owner);

/// Layout parameters. Font sources are borrowed only during LayoutText().
struct TextStyle {
  std::string_view fontName = "Helvetica"; ///< Installed font name, with native fallback.
  std::span<const std::byte> fontData{};   ///< TTF, OTF or collection bytes override fontName.
  float pixelSize = 16; ///< Em height in pixels. Multiply logical size by Window::ContentScale().
  unsigned width = 0;   ///< Wrap width in pixels. Zero uses the measured width.
  TextAlignment alignment = TextAlignment::Left; ///< Horizontal paragraph alignment.
  float lineSpacing = 0;                         ///< Additional space between lines in pixels.
  std::optional<float> letterSpacing = {};       ///< Explicit kerning adjustment, defaulting to font metrics.
  Color color = Color::White;                    ///< Foreground including opacity.
  unsigned height = 0;                           ///< Fixed height in pixels. Zero uses the measured height.
  VerticalTextAlignment verticalAlignment = VerticalTextAlignment::Top; ///< Placement within height.
  unsigned faceIndex{}; ///< Zero-based face in fontData. Use zero with installed names.
  std::span<const FontVariation> variations{}; ///< Up to 32 distinct OpenType design coordinates.
  bool kerning = true;   ///< Use the font's kerning pairs when supported. Explicit spacing can override them.
  bool ligatures = true; ///< Enable standard ligatures. Mandatory script shaping remains native.
  /// Borrowed installed style from SystemFonts() or PickFont(). A nonempty name
  /// requires a matching family in fontName and cannot be combined with fontData.
  std::string_view fontFace{};
};

/// An insertion point at a UTF-8 grapheme boundary. Construct from a byte
/// offset with {offset}. Retain both fields during visual navigation.
struct TextCaret {
  std::size_t offset{}; ///< Byte offset into the original UTF-8 text.
  bool upstream{};      ///< At a wrap or direction change, prefer the end of the preceding logical text.
  /// Compare both offset and affinity.
  bool operator==(const TextCaret &) const = default;
};

/// Physical movement across a visual line, independent of the paragraph's writing direction.
enum class CaretDirection { Left, Right };

/// One visual line, including an empty line after a terminal line break.
struct TextLine {
  std::size_t start; ///< Inclusive UTF-8 byte offset.
  std::size_t end;   ///< Exclusive UTF-8 byte offset, excluding the line terminator.
  Rectf bounds;      ///< Typographic box in y-down layout pixels. An empty line has zero width.
  float baseline;    ///< Baseline y coordinate in layout pixels.
};

/// Immutable, shareable shaped text. Reuse an uploaded rasterization for repeated draws.
/// Keep the layout and its aliases on one thread. Editing geometry is computed on first use.
class DUNE_RENDERER_API TextLayout {
public:
  /// Pixel extent of the layout, before any rasterization.
  [[nodiscard]] Size2u Size() const;
  /// Primary font metrics at the requested pixel size, independent of wrapping and alignment.
  [[nodiscard]] FontMetrics Metrics() const;
  /// Number of faces in the supplied font data. Installed names represent a single selection.
  [[nodiscard]] unsigned FaceCount() const;
  /// Supported primary font axes, valid while a copy of the layout survives.
  [[nodiscard]] std::span<const FontAxis> Axes() const;
  /// Shaped glyphs, valid while a copy of the layout survives. Ligatures can span several characters.
  [[nodiscard]] std::span<const GlyphMetrics> Glyphs() const;
  /// Number of visual lines, including wrapped lines.
  [[nodiscard]] std::size_t LineCount() const;
  /// Nearest UTF-16 insertion index inside the layout, or no value outside its bounds.
  [[nodiscard]] std::optional<std::size_t> HitTest(Vector2f point) const;
  /// Baseline position at a UTF-16 insertion index, or no value for an out-of-range index.
  [[nodiscard]] std::optional<Vector2f> CharacterPosition(std::size_t index) const;
  /// Convert a UTF-8 scalar boundary to UTF-16 code units. Invalid byte offsets return nullopt.
  [[nodiscard]] std::optional<std::size_t> ToUtf16(std::size_t offset) const;
  /// Convert UTF-16 code units to UTF-8 bytes. Rejects split surrogate pairs and out-of-range indices.
  [[nodiscard]] std::optional<std::size_t> ToUtf8(std::size_t index) const;
  /// Borrow all visual lines in top-to-bottom order for the lifetime of the layout or any copy.
  [[nodiscard]] std::span<const TextLine> Lines() const;
  /// Nearest grapheme caret inside the layout including padding, or nullopt outside the pixel box.
  [[nodiscard]] std::optional<TextCaret> HitTestUtf8(Vector2f point) const;
  /// Step across visual grapheme stops, crossing lines at their edges. Stops at either end.
  /// Returns nullopt for an invalid caret or direction.
  [[nodiscard]] std::optional<TextCaret> MoveCaret(TextCaret caret, CaretDirection direction) const;
  /// One-pixel-wide insertion rectangle, or nullopt outside a grapheme boundary.
  [[nodiscard]] std::optional<Rectf> CaretBounds(TextCaret caret) const;
  /// Owned visual spans in layout pixels between UTF-8 byte offsets, in either order.
  /// Invalid grapheme boundaries return nullopt. Equal offsets yield an empty vector.
  [[nodiscard]] std::optional<std::vector<Rectf>> SelectionRects(std::size_t start, std::size_t end) const;
  /// Draw into a new transparent image without initializing a display or renderer.
  [[nodiscard]] std::expected<Image, Error> Rasterize() const;
  /// Rasterize the original paragraph with an optional outline and blurred shadow.
  [[nodiscard]] std::expected<Image, Error> Rasterize(TextEffects effects) const;

private:
  friend class GlyphAtlas;
  friend std::expected<TextLayout, Error> LayoutText(std::string_view, TextStyle);
  explicit TextLayout(std::shared_ptr<const detail::TextEngine> engine);
  std::shared_ptr<const detail::TextEngine> engine;
};

/// A reusable sprite placement referencing one region of a GlyphAtlas.
struct GlyphPlacement {
  Rectu region;      ///< Rectangle to sample from the atlas page.
  Vector2f position; ///< Pixel-aligned top-left within the original layout.
};

/// Fixed-size CPU atlas of white glyph masks. No display or renderer is needed.
/// Add layouts, upload Page() as one texture and call Renderer::DrawGlyphs().
class DUNE_RENDERER_API GlyphAtlas {
public:
  /// Reserve an empty page within the default image limits and a nonzero entry limit up to 65,536.
  explicit GlyphAtlas(Size2u size = { 1024, 1024 }, unsigned capacity = 4096);
  ~GlyphAtlas();
  GlyphAtlas(GlyphAtlas &&) noexcept;
  GlyphAtlas &operator=(GlyphAtlas &&) noexcept;
  GlyphAtlas(const GlyphAtlas &) = delete;
  GlyphAtlas &operator=(const GlyphAtlas &) = delete;

  /// Pack glyphs in visual order. Repeated glyphs in the same layout share a cell.
  /// A full page reports LimitExceeded and retains already packed glyphs.
  /// Use paragraph Rasterize for native color emoji, subpixel positioning and effects.
  [[nodiscard]] std::expected<std::vector<GlyphPlacement>, Error> Add(const TextLayout &layout);
  /// Borrow the pixel page. Update any uploaded texture after adding new glyphs.
  [[nodiscard]] const Image &Page() const;
  /// Number of cached nonempty glyphs.
  [[nodiscard]] std::size_t GlyphCount() const;
  /// Empty the page and invalidate all placements referencing this page.
  void Clear();

private:
  struct Data;
  std::unique_ptr<Data> data;
};

/// Shape UTF-8 using CoreText, DirectWrite or optional Pango and Cairo.
/// Empty text yields one editable line with an empty glyph range and a transparent raster.
/// Reports InvalidArgument if the text cannot fit a fixed height, LimitExceeded
/// above the default image budget and Unsupported for unavailable font sources
/// or backends. Keep the layout and its aliases on one thread.
[[nodiscard]] DUNE_RENDERER_API std::expected<TextLayout, Error> LayoutText(std::string_view text,
                                                                            TextStyle style = {});
/// @}
} // namespace dune
