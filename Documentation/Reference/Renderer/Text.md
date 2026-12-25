# Text · Dune Renderer

[API index](../README.md) · [Renderer guide](../../Modules/Renderer.md) · [Renderer/Font example](../../../Examples/Renderer/Font.cpp)

Link `Dune::Renderer` and include [`<Dune/Renderer/Text.hpp>`](../../../Include/Dune/Renderer/Text.hpp). Keep each renderer and its resources together. Window presentation runs on the main thread. Offscreen software drawing needs no display. Frame coordinates use physical pixels.

## TextAlignment

```cpp
enum class TextAlignment
```

Paragraph alignment within the available line width.

| Enumerator | Contract |
| --- | --- |
| `Left` | Align to the leading x edge. |
| `Center` | Center the line. |
| `Right` | Align to the trailing x edge. |

## VerticalTextAlignment

```cpp
enum class VerticalTextAlignment
```

Placement of a whole paragraph inside a fixed-height layout.

| Enumerator | Contract |
| --- | --- |
| `Top` | All extra space below the text. |
| `Center` | Split extra space, leaving an odd pixel below the text. |
| `Bottom` | All extra space above the text. |

## FontMetrics

```cpp
struct FontMetrics
```

Typographic distances of the selected primary font in physical pixels. Fallback glyphs may extend beyond these distances.

| Member | Contract |
| --- | --- |
| `float ascent` | Distance above the baseline. |
| `float descent` | Distance below the baseline. |
| `float leading` | Suggested line gap, excluding TextStyle::lineSpacing. |
| `float capHeight` | Height of capital letters, zero when unavailable. |
| `float xHeight` | Height of a lowercase x, zero when unavailable. |

## FontVariation

```cpp
struct FontVariation
```

A four-byte OpenType axis tag, such as "wght", and an absolute design coordinate.

| Member | Contract |
| --- | --- |
| `std::string_view tag` | Four printable ASCII bytes. Borrowed only for LayoutText. |
| `float value` | Finite value within the selected face's range. |

## FontAxis

```cpp
struct FontAxis
```

An available variation axis of the primary font.

| Member | Contract |
| --- | --- |
| `std::array<char, 4> tag` | OpenType tag in reading order. |
| `float minimum` | Smallest supported coordinate. |
| `float defaultValue` | Default design coordinate. |
| `float maximum` | Largest supported coordinate. |
| `std::string_view Tag() const noexcept` | Borrow the tag for a FontVariation or comparison. |

## GlyphMetrics

```cpp
struct GlyphMetrics
```

One shaped glyph in visual run order. Positions are in y-down layout pixels.

| Member | Contract |
| --- | --- |
| `unsigned id` | Native glyph number, local to the selected face. |
| `unsigned face` | Layout-local font index, including fallback. |
| `std::size_t cluster` | UTF-16 offset of the source cluster, possibly shared between glyphs. |
| `unsigned line` | Zero-based visual line index. |
| `Vector2f position` | Baseline origin after kerning, offsets and alignment. |
| `Vector2f advance` | Pen displacement in pixels. |
| `Rectf ink` | Unrounded ink bounds relative to position. May be empty for spaces. |

## TextEffects

```cpp
struct TextEffects
```

Optional CPU effects, clipped to the layout box. Leave room using alignment and fixed dimensions.

| Member | Contract |
| --- | --- |
| `unsigned outlineWidth{}` | Circular coverage dilation in pixels, up to 32. Zero disables it. |
| `Color outlineColor = Color::Black` | Outline tint, behind the original glyphs. |
| `Vector2i shadowOffset{}` | Integer pixel displacement of the shadow. |
| `float shadowBlur{}` | Gaussian sigma in [0,32]. Zero gives a hard shadow. |
| `Color shadowColor = Color::Transparent` | Transparent disables the shadow. |

## SystemFont

```cpp
struct SystemFont
```

One installed face. Names are owned UTF-8 strings specific to this host and text backend.

| Member | Contract |
| --- | --- |
| `std::string family` | Pass to TextStyle::fontName. |
| `std::string style` | Pass to TextStyle::fontFace, for example "Bold Italic". |
| `auto operator<=>(const SystemFont &) const = default` | Compare by family, then style, in UTF-8 byte order. |

## SystemFonts

```cpp
std::expected<std::vector<SystemFont>, Error> SystemFonts()
```

Take a sorted, duplicate-free snapshot without opening a window. An empty result means no named faces were found. Reports Unsupported without a text backend and LimitExceeded above 65,536 faces or 16 MiB of name data.

## FindSystemFont

```cpp
std::optional<SystemFont> FindSystemFont(std::span<const SystemFont> fonts, std::string_view family, std::string_view style = {})
```

Search a snapshot, ignoring ASCII case. An empty style prefers Regular, Normal, Book or Roman, then the first face in the family. Returns a copy of the match or nullopt. Does not consult the OS or substitute families.

## PickFont

```cpp
std::expected<std::optional<SystemFont>, Error> PickFont(const Window &owner)
```

Show a modal family and face picker on macOS and Windows. Call on the main thread with a live window and keep it open until the dialog closes. Returns nullopt on cancellation, Unsupported where no dialog is available. Choose the layout size independently with TextStyle::pixelSize.

## TextStyle

```cpp
struct TextStyle
```

Layout parameters. Font sources are borrowed only during LayoutText().

| Member | Contract |
| --- | --- |
| `std::string_view fontName = "Helvetica"` | Installed font name, with native fallback. |
| `std::span<const std::byte> fontData{}` | TTF, OTF or collection bytes override fontName. |
| `float pixelSize = 16` | Em height in pixels. Multiply logical size by Window::ContentScale(). |
| `unsigned width = 0` | Wrap width in pixels. Zero uses the measured width. |
| `TextAlignment alignment = TextAlignment::Left` | Horizontal paragraph alignment. |
| `float lineSpacing = 0` | Additional space between lines in pixels. |
| `std::optional<float> letterSpacing = {}` | Explicit kerning adjustment, defaulting to font metrics. |
| `Color color = Color::White` | Foreground including opacity. |
| `unsigned height = 0` | Fixed height in pixels. Zero uses the measured height. |
| `VerticalTextAlignment verticalAlignment = VerticalTextAlignment::Top` | Placement within height. |
| `unsigned faceIndex{}` | Zero-based face in fontData. Use zero with installed names. |
| `std::span<const FontVariation> variations{}` | Up to 32 distinct OpenType design coordinates. |
| `bool kerning = true` | Use the font's kerning pairs when supported. Explicit spacing can override them. |
| `bool ligatures = true` | Enable standard ligatures. Mandatory script shaping remains native. |
| `std::string_view fontFace{}` | Borrowed installed style from SystemFonts() or PickFont(). A nonempty name requires a matching family in fontName and cannot be combined with fontData. |

## TextCaret

Use [editing geometry](../../Modules/Renderer.md#editing-geometry) to distinguish the two visual positions at a line wrap or directional boundary.

```cpp
struct TextCaret
```

An insertion point at a UTF-8 grapheme boundary. Construct from a byte offset with {offset}. Retain both fields during visual navigation.

| Member | Contract |
| --- | --- |
| `std::size_t offset{}` | Byte offset into the original UTF-8 text. |
| `bool upstream{}` | At a wrap or direction change, prefer the end of the preceding logical text. |
| `bool operator==(const TextCaret &) const = default` | Compare both offset and affinity. |

## CaretDirection

```cpp
enum class CaretDirection
```

Physical movement across a visual line, independent of the paragraph's writing direction.

`Left` · `Right`

## TextLine

```cpp
struct TextLine
```

One visual line, including an empty line after a terminal line break.

| Member | Contract |
| --- | --- |
| `std::size_t start` | Inclusive UTF-8 byte offset. |
| `std::size_t end` | Exclusive UTF-8 byte offset, excluding the line terminator. |
| `Rectf bounds` | Typographic box in y-down layout pixels. An empty line has zero width. |
| `float baseline` | Baseline y coordinate in layout pixels. |

## TextLayout

See [editing geometry](../../Modules/Renderer.md#editing-geometry) and [the editor](../../../Examples/Renderer/Editor.cpp) for UTF-8 selection and visual movement.

```cpp
class TextLayout
```

Immutable, shareable shaped text. Reuse an uploaded rasterization for repeated draws. Keep the layout and its aliases on one thread. Editing geometry is computed on first use.

| Member | Contract |
| --- | --- |
| `Size2u Size() const` | Pixel extent of the layout, before any rasterization. |
| `FontMetrics Metrics() const` | Primary font metrics at the requested pixel size, independent of wrapping and alignment. |
| `unsigned FaceCount() const` | Number of faces in the supplied font data. Installed names represent a single selection. |
| `std::span<const FontAxis> Axes() const` | Supported primary font axes, valid while a copy of the layout survives. |
| `std::span<const GlyphMetrics> Glyphs() const` | Shaped glyphs, valid while a copy of the layout survives. Ligatures can span several characters. |
| `std::size_t LineCount() const` | Number of visual lines, including wrapped lines. |
| `std::optional<std::size_t> HitTest(Vector2f point) const` | Nearest UTF-16 insertion index inside the layout, or no value outside its bounds. |
| `std::optional<Vector2f> CharacterPosition(std::size_t index) const` | Baseline position at a UTF-16 insertion index, or no value for an out-of-range index. |
| `std::optional<std::size_t> ToUtf16(std::size_t offset) const` | Convert a UTF-8 scalar boundary to UTF-16 code units. Invalid byte offsets return nullopt. |
| `std::optional<std::size_t> ToUtf8(std::size_t index) const` | Convert UTF-16 code units to UTF-8 bytes. Rejects split surrogate pairs and out-of-range indices. |
| `std::span<const TextLine> Lines() const` | Borrow all visual lines in top-to-bottom order for the lifetime of the layout or any copy. |
| `std::optional<TextCaret> HitTestUtf8(Vector2f point) const` | Nearest grapheme caret inside the layout including padding, or nullopt outside the pixel box. |
| `std::optional<TextCaret> MoveCaret(TextCaret caret, CaretDirection direction) const` | Step across visual grapheme stops, crossing lines at their edges. Stops at either end. Returns nullopt for an invalid caret or direction. |
| `std::optional<Rectf> CaretBounds(TextCaret caret) const` | One-pixel-wide insertion rectangle, or nullopt outside a grapheme boundary. |
| `std::optional<std::vector<Rectf>> SelectionRects(std::size_t start, std::size_t end) const` | Owned visual spans in layout pixels between UTF-8 byte offsets, in either order. Invalid grapheme boundaries return nullopt. Equal offsets yield an empty vector. |
| `std::expected<Image, Error> Rasterize() const` | Draw into a new transparent image without initializing a display or renderer. |
| `std::expected<Image, Error> Rasterize(TextEffects effects) const` | Rasterize the original paragraph with an optional outline and blurred shadow. |

## GlyphPlacement

```cpp
struct GlyphPlacement
```

A reusable sprite placement referencing one region of a GlyphAtlas.

| Member | Contract |
| --- | --- |
| `Rectu region` | Rectangle to sample from the atlas page. |
| `Vector2f position` | Pixel-aligned top-left within the original layout. |

## GlyphAtlas

```cpp
class GlyphAtlas
```

Fixed-size CPU atlas of white glyph masks. No display or renderer is needed. Add layouts, upload Page() as one texture and call Renderer::DrawGlyphs().

| Member | Contract |
| --- | --- |
| `explicit GlyphAtlas(Size2u size = { 1024, 1024 }, unsigned capacity = 4096)` | Reserve an empty page within the default image limits and a nonzero entry limit up to 65,536. |
| `~GlyphAtlas()` | Release owned resources. |
| `GlyphAtlas(GlyphAtlas &&) noexcept` | Transfer ownership from the source. |
| `GlyphAtlas &operator=(GlyphAtlas &&) noexcept` | Transfer ownership from the source. |
| `GlyphAtlas(const GlyphAtlas &) = delete` | Deleted overload. |
| `GlyphAtlas &operator=(const GlyphAtlas &) = delete` | Deleted overload. |
| `std::expected<std::vector<GlyphPlacement>, Error> Add(const TextLayout &layout)` | Pack glyphs in visual order. Repeated glyphs in the same layout share a cell. A full page reports LimitExceeded and retains already packed glyphs. Use paragraph Rasterize for native color emoji, subpixel positioning and effects. |
| `const Image &Page() const` | Borrow the pixel page. Update any uploaded texture after adding new glyphs. |
| `std::size_t GlyphCount() const` | Number of cached nonempty glyphs. |
| `void Clear()` | Empty the page and invalidate all placements referencing this page. |

## LayoutText

```cpp
std::expected<TextLayout, Error> LayoutText(std::string_view text, TextStyle style = {})
```

Shape UTF-8 using CoreText, DirectWrite or optional Pango and Cairo. Empty text yields one editable line with an empty glyph range and a transparent raster. Reports InvalidArgument if the text cannot fit a fixed height, LimitExceeded above the default image budget and Unsupported for unavailable font sources or backends. Keep the layout and its aliases on one thread.
