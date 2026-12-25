#include "Internal.hpp"
#include "SystemFonts.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include <Dune/Window.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
// clang-format on
#include <commdlg.h>
#include <d2d1.h>
#include <dwrite_3.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace dune::detail {
namespace {
using Microsoft::WRL::ComPtr;

// WIC requires a COM apartment only while rasterizing. Leave any apartment
// selected by the caller in place and balance our own successful calls.
struct Apartment {
  const HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

  Apartment() = default;
  Apartment(const Apartment &) = delete;
  Apartment &operator=(const Apartment &) = delete;
  ~Apartment() {
    if (SUCCEEDED(status)) {
      CoUninitialize();
    }
  }
};

std::wstring Wide(std::string_view text) {
  if (text.empty()) {
    return {};
  }
  // Byte counts have already been bounded by LayoutText.
  const int length = static_cast<int>(text.size());
  std::wstring result(text.size(), L'\0');
  const int count =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), length);
  result.resize(static_cast<std::size_t>(count));
  return result;
}

// Use the same locale preference during discovery, dialog conversion and layout.
std::string FontName(IDWriteLocalizedStrings &names) {
  UINT32 index{};
  BOOL found{};
  if (FAILED(names.FindLocaleName(L"en-us", &index, &found)) || !found) {
    index = 0;
  }
  UINT32 length{};
  if (FAILED(names.GetStringLength(index, &length)) || !length || length > 4096) {
    return {};
  }
  std::wstring wide(length + 1, L'\0');
  if (FAILED(names.GetString(index, wide.data(), length + 1))) {
    return {};
  }
  const auto count = static_cast<int>(length);
  const int bytes =
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), count, nullptr, 0, nullptr, nullptr);
  if (bytes <= 0 || bytes > 4096) {
    return {};
  }
  std::string result(static_cast<std::size_t>(bytes), '\0');
  if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), count, result.data(), bytes, nullptr,
                           nullptr) ||
      result.contains('\0')) {
    return {};
  }
  return result;
}

std::string FamilyName(IDWriteFontFamily &family) {
  ComPtr<IDWriteLocalizedStrings> names;
  return SUCCEEDED(family.GetFamilyNames(names.GetAddressOf())) ? FontName(*names.Get()) : std::string{};
}

std::string FaceName(IDWriteFont &font) {
  ComPtr<IDWriteLocalizedStrings> names;
  return SUCCEEDED(font.GetFaceNames(names.GetAddressOf())) ? FontName(*names.Get()) : std::string{};
}

struct FontProperties {
  DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
  DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL;
  DWRITE_FONT_STRETCH stretch = DWRITE_FONT_STRETCH_NORMAL;
};

// The factory owns the loader registration. This object is destroyed after
// the last layout, face and font collection made with that registration.
struct Registration {
  ComPtr<IDWriteFactory5> factory;
  ComPtr<IDWriteInMemoryFontFileLoader> loader;
  bool registered{};

  Registration() = default;
  Registration(const Registration &) = delete;
  ~Registration() {
    if (registered) {
      factory->UnregisterFontFileLoader(loader.Get());
    }
  }

  std::expected<void, Error> Open(const ComPtr<IDWriteFactory> &base, const TextStyle &style,
                                  ComPtr<IDWriteFontCollection> &fonts, std::wstring &name) {
    if (FAILED(base.As(&factory)) || FAILED(factory->CreateInMemoryFontFileLoader(loader.GetAddressOf())) ||
        FAILED(factory->RegisterFontFileLoader(loader.Get()))) {
      return std::unexpected(
          Error{ ErrorCode::Unsupported, "DirectWrite in-memory fonts require IDWriteFactory5" });
    }
    registered = true;
    ComPtr<IDWriteFontFile> file;
    ComPtr<IDWriteFontFaceReference> reference;
    ComPtr<IDWriteFontSetBuilder> builder;
    ComPtr<IDWriteFontSet> set;
    ComPtr<IDWriteFontCollection1> collection;
    IDWriteFactory3 *sets = factory.Get();
    // A null owner tells DirectWrite to copy the borrowed data before return.
    if (FAILED(loader->CreateInMemoryFontFileReference(base.Get(), style.fontData.data(),
                                                       static_cast<UINT32>(style.fontData.size()), nullptr,
                                                       file.GetAddressOf())) ||
        FAILED(sets->CreateFontFaceReference(file.Get(), style.faceIndex, DWRITE_FONT_SIMULATIONS_NONE,
                                             reference.GetAddressOf())) ||
        FAILED(sets->CreateFontSetBuilder(builder.GetAddressOf())) ||
        FAILED(builder->AddFontFaceReference(reference.Get())) ||
        FAILED(builder->CreateFontSet(set.GetAddressOf())) ||
        FAILED(sets->CreateFontCollectionFromFontSet(set.Get(), collection.GetAddressOf()))) {
      return std::unexpected(
          Error{ ErrorCode::InvalidData, "Cannot create a private DirectWrite font collection" });
    }
    fonts = collection;
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteLocalizedStrings> names;
    UINT32 length{};
    if (FAILED(fonts->GetFontFamily(0, family.GetAddressOf())) ||
        FAILED(family->GetFamilyNames(names.GetAddressOf())) || FAILED(names->GetStringLength(0, &length)) ||
        !length || length > 4096) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Missing private font family name" });
    }
    name.resize(length + 1);
    if (FAILED(names->GetString(0, name.data(), length + 1))) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Cannot read private font family name" });
    }
    name.resize(length);
    return {};
  }
};

struct Face {
  ComPtr<IDWriteFontFace> font;
  float size{};
};

std::vector<FontAxis> Axes(IDWriteFont *font, ComPtr<IDWriteFontResource> &resource) {
  ComPtr<IDWriteFontFace> base;
  ComPtr<IDWriteFontFace5> variable;
  if (FAILED(font->CreateFontFace(base.GetAddressOf())) || FAILED(base.As(&variable)) ||
      !variable->HasVariations() || FAILED(variable->GetFontResource(resource.GetAddressOf()))) {
    return {};
  }
  const auto count = resource->GetFontAxisCount();
  if (count > 65536) {
    return {};
  }
  std::vector<DWRITE_FONT_AXIS_RANGE> ranges(count);
  std::vector<DWRITE_FONT_AXIS_VALUE> defaults(count);
  if (FAILED(resource->GetFontAxisRanges(ranges.data(), count)) ||
      FAILED(resource->GetDefaultFontAxisValues(defaults.data(), count))) {
    return {};
  }
  std::vector<FontAxis> result;
  for (unsigned i = 0; i < count; ++i) {
    const auto &range = ranges[i];
    if (range.minValue < range.maxValue) {
      const auto tag = static_cast<unsigned>(range.axisTag);
      result.push_back({ { static_cast<char>(tag), static_cast<char>(tag >> 8), static_cast<char>(tag >> 16),
                           static_cast<char>(tag >> 24) },
                         range.minValue,
                         defaults[i].value,
                         range.maxValue });
    }
  }
  return result;
}

struct DirectWriteLayout final : TextEngine {
  std::unique_ptr<Registration> registration;
  std::vector<Face> faces;
  ComPtr<IDWriteTextLayout> layout;
  std::vector<DWRITE_LINE_METRICS> lines;
  UINT32 count;
  Color color;

  DirectWriteLayout(TextFrame bounds, FontMetrics metrics, ComPtr<IDWriteTextLayout> layout,
                    std::vector<DWRITE_LINE_METRICS> lines, UINT32 count, Color color)
      : TextEngine(bounds, metrics), layout(std::move(layout)), lines(std::move(lines)), count(count),
        color(color) {}

  std::size_t LineCount() const override {
    return lines.size();
  }

  void CollectGeometry(TextGeometry &map) const override {
    const auto &bytes = Indices().bytes;
    float top = static_cast<float>(bounds.top);
    UINT32 index{};
    for (const auto &line : lines) {
      FLOAT x{}, y{};
      DWRITE_HIT_TEST_METRICS hit{};
      layout->HitTestTextPosition(index, FALSE, &x, &y, &hit);
      map.Line(bytes[index], x, top, line.height, top + line.baseline);
      top += line.height;
      index += line.length;
    }
    // Query once per shaped cluster. A ligature can cover several
    // graphemes and carry one shared advance.
    for (index = 0; index < count;) {
      FLOAT x{}, y{};
      DWRITE_HIT_TEST_METRICS hit{};
      if (FAILED(layout->HitTestTextPosition(index, FALSE, &x, &y, &hit)) || hit.textPosition > count ||
          hit.length > count - hit.textPosition || hit.textPosition + hit.length <= index) {
        break;
      }
      const bool rtl = (hit.bidiLevel & 1) != 0;
      const auto right = hit.left + hit.width;
      const auto end = hit.textPosition + hit.length;
      map.Edge(bytes[hit.textPosition], false, rtl ? right : hit.left);
      map.Edge(bytes[end], true, rtl ? hit.left : right);
      index = end;
    }
  }

  std::optional<std::size_t> HitTest(Vector2f point) const override {
    BOOL trailing{}, inside{};
    DWRITE_HIT_TEST_METRICS hit{};
    if (FAILED(layout->HitTestPoint(point.x, point.y, &trailing, &inside, &hit))) {
      return {};
    }
    // Padding still maps to the nearest insertion point. Move past the
    // complete cluster on its trailing half, including surrogate pairs.
    return std::min(count, hit.textPosition + (trailing ? hit.length : 0u));
  }

  std::optional<Vector2f> CharacterPosition(std::size_t index) const override {
    if (index > count) {
      return {};
    }
    Vector2f point{};
    DWRITE_HIT_TEST_METRICS hit{};
    if (FAILED(layout->HitTestTextPosition(static_cast<UINT32>(index), FALSE, &point.x, &point.y, &hit))) {
      return {};
    }

    // DirectWrite gives the top of a line. Each visual line can have its
    // own baseline when native fallback introduces another typeface.
    std::size_t end = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
      end += lines[i].length;
      if (index < end || i + 1 == lines.size()) {
        point.y += lines[i].baseline;
        return point;
      }
    }
    return {};
  }

  std::expected<Image, Error> Rasterize() const override {
    return Paint(bounds, color, nullptr, {});
  }

  std::expected<Image, Error> Mask(const GlyphMetrics &glyph, Size2u size, Vector2f origin) const override {
    return Paint({ size, size.y, 0 }, Color::White, &glyph, origin);
  }

  std::expected<Image, Error> Paint(TextFrame bounds, Color color, const GlyphMetrics *glyph,
                                    Vector2f origin) const {
    Apartment apartment;
    if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot initialize COM for text rendering" });
    }

    ComPtr<IWICImagingFactory> imaging;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(imaging.GetAddressOf()))) ||
        FAILED(imaging->CreateBitmap(bounds.size.x, bounds.contentHeight, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapCacheOnLoad, bitmap.GetAddressOf()))) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot allocate WIC text bitmap" });
    }

    {
      ComPtr<ID2D1Factory> factory;
      ComPtr<ID2D1RenderTarget> target;
      ComPtr<ID2D1SolidColorBrush> white;
      const auto properties = D2D1::RenderTargetProperties(
          D2D1_RENDER_TARGET_TYPE_SOFTWARE,
          D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
      if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) ||
          FAILED(factory->CreateWicBitmapRenderTarget(bitmap.Get(), properties, target.GetAddressOf())) ||
          FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f, 1.f), white.GetAddressOf()))) {
        return std::unexpected(Error{ ErrorCode::Platform, "Cannot create Direct2D software text target" });
      }

      target->BeginDraw();
      target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
      target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
      if (glyph) {
        const auto &face = faces[glyph->face];
        const auto code = static_cast<UINT16>(glyph->id);
        const float advance = 0;
        const DWRITE_GLYPH_OFFSET offset{};
        const DWRITE_GLYPH_RUN single{ face.font.Get(), face.size, 1, &code, &advance, &offset, FALSE, 0 };
        target->DrawGlyphRun(D2D1::Point2F(origin.x, origin.y), &single, white.Get(),
                             DWRITE_MEASURING_MODE_NATURAL);
      } else {
        target->DrawTextLayout(D2D1::Point2F(), layout.Get(), white.Get());
      }
      if (FAILED(target->EndDraw())) {
        return std::unexpected(Error{ ErrorCode::Platform, "Direct2D text rendering failed" });
      }
    }

    // Use the alpha plane as coverage. Applying the tint in straight RGBA
    // keeps the original RGB intact even at very low edge opacity.
    Image image{ bounds.size };
    const UINT stride = bounds.size.x * static_cast<UINT>(sizeof(Color));
    auto content = image.Pixels().subspan(bounds.top * bounds.size.x, bounds.contentHeight * bounds.size.x);
    if (FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(content.size_bytes()),
                                  reinterpret_cast<BYTE *>(content.data())))) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot read WIC text pixels" });
    }
    for (auto &pixel : content) {
      const auto alpha = static_cast<std::uint8_t>((pixel.a * color.a + 127) / 255);
      pixel = alpha ? Color{ color.r, color.g, color.b, alpha } : Color::Transparent;
    }
    return image;
  }
};

// IDWriteTextLayout::Draw supplies the actual shaped runs, including
// fallback faces and cluster maps. No WIC bitmap is required for measurement.
class Collector final : public IDWriteTextRenderer {
  ULONG references = 1;
  DirectWriteLayout &paragraph;
  ComPtr<IDWriteFactory4> factory;
  std::vector<unsigned> lineEnds;

public:
  Collector(DirectWriteLayout &text, const ComPtr<IDWriteFactory> &base) : paragraph(text) {
    // Older Windows 10 builds need the manual origin calculation below.
    (void)base.As(&factory);
    unsigned end{};
    for (const auto &line : text.lines) {
      end += line.length;
      lineEnds.push_back(end);
    }
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
    if (!result) {
      return E_POINTER;
    }
    *result = nullptr;
    if (id == __uuidof(IUnknown) || id == __uuidof(IDWriteTextRenderer) ||
        id == __uuidof(IDWritePixelSnapping)) {
      *result = static_cast<IDWriteTextRenderer *>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return ++references;
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const auto remaining = --references;
    if (!remaining) {
      delete this;
    }
    return remaining;
  }
  HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void *, BOOL *disabled) override {
    *disabled = TRUE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetCurrentTransform(void *, DWRITE_MATRIX *transform) override {
    *transform = { 1, 0, 0, 1, 0, 0 };
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void *, FLOAT *pixels) override {
    *pixels = 1;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawUnderline(void *, FLOAT, FLOAT, const DWRITE_UNDERLINE *,
                                          IUnknown *) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawStrikethrough(void *, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH *,
                                              IUnknown *) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawInlineObject(void *, FLOAT, FLOAT, IDWriteInlineObject *, BOOL, BOOL,
                                             IUnknown *) override {
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE DrawGlyphRun(void *, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE mode,
                                         const DWRITE_GLYPH_RUN *run,
                                         const DWRITE_GLYPH_RUN_DESCRIPTION *description, IUnknown *) override
      try {
    if (!run->glyphCount) {
      return S_OK;
    }
    if (!run->fontFace || run->isSideways || run->glyphCount > MaxGlyphs - paragraph.glyphs.size()) {
      return E_FAIL;
    }
    auto &faces = paragraph.faces;
    const auto current = std::ranges::find_if(faces, [&](const Face &entry) {
      return entry.font.Get() == run->fontFace && entry.size == run->fontEmSize;
    });
    const auto face = static_cast<unsigned>(current - faces.begin());
    if (current == faces.end()) {
      Face entry;
      entry.font = run->fontFace;
      entry.size = run->fontEmSize;
      faces.push_back(std::move(entry));
    }
    DWRITE_FONT_METRICS units{};
    run->fontFace->GetMetrics(&units);
    std::vector<DWRITE_GLYPH_METRICS> boxes(run->glyphCount);
    if (!units.designUnitsPerEm || FAILED(run->fontFace->GetDesignGlyphMetrics(
                                       run->glyphIndices, run->glyphCount, boxes.data(), FALSE))) {
      return E_FAIL;
    }
    const float scale = run->fontEmSize / units.designUnitsPerEm;
    const float direction = (run->bidiLevel & 1) ? -1.f : 1.f;
    // RTL glyphs are drawn from their right edge. Kerning and tracking can
    // change the pen advance without moving that edge by the same amount.
    std::vector<D2D1_POINT_2F> origins;
    if (direction < 0 && factory) {
      origins.resize(run->glyphCount);
      if (FAILED(factory->ComputeGlyphOrigins(run, mode, { x, y }, nullptr, origins.data()))) {
        return E_FAIL;
      }
    }
    std::vector<unsigned> clusters(run->glyphCount, UINT32_MAX);
    unsigned cluster = description ? description->textPosition : 0;
    if (description && description->clusterMap) {
      for (unsigned i = 0; i < description->stringLength; ++i) {
        const auto first = description->clusterMap[i];
        if (first < clusters.size()) {
          clusters[first] = std::min(clusters[first], description->textPosition + i);
        }
      }
    }
    for (unsigned i = 0; i < run->glyphCount; ++i) {
      if (clusters[i] != UINT32_MAX) {
        cluster = clusters[i];
      }
      const auto &box = boxes[i];
      const float nominal = box.advanceWidth * scale;
      const float advance = run->glyphAdvances ? run->glyphAdvances[i] : nominal;
      const auto shift = run->glyphOffsets ? run->glyphOffsets[i] : DWRITE_GLYPH_OFFSET{};
      const auto origin =
          origins.empty()
              ? D2D1_POINT_2F{ x + direction * shift.advanceOffset - (direction < 0 ? nominal : 0.f),
                               y - shift.ascenderOffset }
              : origins[i];
      const auto line = static_cast<unsigned>(std::upper_bound(lineEnds.begin(), lineEnds.end(), cluster) -
                                              lineEnds.begin());
      const Rectf ink{
        box.leftSideBearing * scale, (box.topSideBearing - box.verticalOriginY) * scale,
        (static_cast<float>(box.advanceWidth) - box.leftSideBearing - box.rightSideBearing) * scale,
        (static_cast<float>(box.advanceHeight) - box.topSideBearing - box.bottomSideBearing) * scale
      };
      paragraph.glyphs.push_back({ run->glyphIndices[i],
                                   face,
                                   cluster,
                                   line,
                                   { origin.x, origin.y + paragraph.bounds.top },
                                   { direction * advance, 0 },
                                   ink });
      x += direction * advance;
    }
    return S_OK;
  } catch (...) {
    // Never propagate C++ exceptions through a COM callback.
    return E_OUTOFMEMORY;
  }
};

std::expected<FontMetrics, Error> ResolveFontMetrics(IDWriteFontCollection &fonts, std::wstring &name,
                                                     const TextStyle &style, std::vector<FontAxis> &axes,
                                                     std::vector<DWRITE_FONT_AXIS_VALUE> &coordinates,
                                                     FontProperties &properties) {
  UINT32 index{};
  BOOL found{};
  if (FAILED(fonts.FindFamilyName(name.c_str(), &index, &found))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot look up the requested font family" });
  }
  if (!found) {
    if (!style.fontFace.empty()) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Requested system font family is unavailable" });
    }
    name = L"Segoe UI";
    if (FAILED(fonts.FindFamilyName(name.c_str(), &index, &found)) || !found) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "No requested or fallback font available" });
    }
  }

  ComPtr<IDWriteFontFamily> family;
  ComPtr<IDWriteFont> font;
  if (FAILED(fonts.GetFontFamily(index, family.GetAddressOf()))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot read DirectWrite family" });
  }
  if (!style.fontFace.empty()) {
    const auto count = family->GetFontCount();
    for (UINT32 i = 0; i < count; ++i) {
      ComPtr<IDWriteFont> candidate;
      if (SUCCEEDED(family->GetFont(i, candidate.GetAddressOf())) &&
          candidate->GetSimulations() == DWRITE_FONT_SIMULATIONS_NONE &&
          FaceName(*candidate.Get()) == style.fontFace) {
        font = std::move(candidate);
        break;
      }
    }
    if (!font) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Requested system font face is unavailable" });
    }
    properties = { font->GetWeight(), font->GetStyle(), font->GetStretch() };
  } else if (FAILED(family->GetFirstMatchingFont(properties.weight, properties.stretch, properties.style,
                                                 font.GetAddressOf()))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot select a DirectWrite font" });
  }
  ComPtr<IDWriteFontResource> resource;
  axes = Axes(font.Get(), resource);
  if (auto result = CheckAxes(axes, style.variations); !result) {
    return std::unexpected(result.error());
  }
  DWRITE_FONT_METRICS units{};
  if (style.variations.empty()) {
    font->GetMetrics(&units);
  } else {
    // Use the same coordinates for primary metrics, uniform line spacing
    // and shaping. Variable fonts can change vertical metrics too.
    for (const auto &[tag, value] : style.variations) {
      const auto code =
          static_cast<DWRITE_FONT_AXIS_TAG>(DWRITE_MAKE_OPENTYPE_TAG(tag[0], tag[1], tag[2], tag[3]));
      coordinates.push_back({ code, value });
    }
    ComPtr<IDWriteFontFace5> instance;
    if (!resource ||
        FAILED(resource->CreateFontFace(font->GetSimulations(), coordinates.data(),
                                        static_cast<UINT32>(coordinates.size()), instance.GetAddressOf()))) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Cannot instantiate DirectWrite font axes" });
    }
    static_cast<IDWriteFontFace *>(instance.Get())->GetMetrics(&units);
  }
  if (!units.designUnitsPerEm) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid font design units" });
  }
  const float scale = style.pixelSize / units.designUnitsPerEm;
  return FontMetrics{ units.ascent * scale, units.descent * scale, units.lineGap * scale,
                      units.capHeight * scale, units.xHeight * scale };
}
} // namespace

std::expected<void, Error> EnumerateFonts(FontCatalog &catalog) {
  ComPtr<IDWriteFactory> factory;
  ComPtr<IDWriteFontCollection> collection;
  if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown **>(factory.GetAddressOf()))) ||
      FAILED(factory->GetSystemFontCollection(collection.GetAddressOf(), TRUE))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot access DirectWrite system fonts" });
  }
  const auto families = collection->GetFontFamilyCount();
  for (UINT32 i = 0; i < families; ++i) {
    ComPtr<IDWriteFontFamily> family;
    if (FAILED(collection->GetFontFamily(i, family.GetAddressOf()))) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot enumerate DirectWrite families" });
    }
    const auto name = FamilyName(*family.Get());
    const auto count = family->GetFontCount();
    for (UINT32 j = 0; j < count; ++j) {
      ComPtr<IDWriteFont> font;
      if (FAILED(family->GetFont(j, font.GetAddressOf()))) {
        return std::unexpected(Error{ ErrorCode::Platform, "Cannot enumerate DirectWrite faces" });
      }
      if (font->GetSimulations() == DWRITE_FONT_SIMULATIONS_NONE) {
        if (auto added = catalog.Add(name, FaceName(*font.Get())); !added) {
          return added;
        }
      }
    }
  }
  return {};
}

std::expected<std::shared_ptr<TextEngine>, Error> ShapeText(std::string_view text, TextStyle style) {
  const auto content = text.empty() ? std::wstring{ L"\u200b" } : Wide(text);
  auto name = style.fontData.empty() ? Wide(style.fontName) : std::wstring{};
  if (content.empty()) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid UTF-8 text" });
  }

  std::unique_ptr<Registration> registration;
  ComPtr<IDWriteFactory> factory;
  ComPtr<IDWriteFontCollection> fonts;
  if (FAILED(DWriteCreateFactory(
          style.fontData.empty() ? DWRITE_FACTORY_TYPE_SHARED : DWRITE_FACTORY_TYPE_ISOLATED,
          __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(factory.GetAddressOf())))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot create DirectWrite factory" });
  }
  if (!style.fontData.empty()) {
    registration = std::make_unique<Registration>();
    auto result = registration->Open(factory, style, fonts, name);
    if (!result) {
      return std::unexpected(result.error());
    }
  } else if (FAILED(factory->GetSystemFontCollection(fonts.GetAddressOf()))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot access DirectWrite system fonts" });
  }
  std::vector<FontAxis> axes;
  std::vector<DWRITE_FONT_AXIS_VALUE> coordinates;
  FontProperties properties;
  const auto metrics = ResolveFontMetrics(*fonts.Get(), name, style, axes, coordinates, properties);
  if (!metrics) {
    return std::unexpected(metrics.error());
  }

  ComPtr<IDWriteTextFormat> format;
  if (FAILED(factory->CreateTextFormat(name.c_str(), fonts.Get(), properties.weight, properties.style,
                                       properties.stretch, style.pixelSize, L"en-us",
                                       format.GetAddressOf()))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot create DirectWrite text format" });
  }
  DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING;
  if (style.alignment == TextAlignment::Center) {
    alignment = DWRITE_TEXT_ALIGNMENT_CENTER;
  } else if (style.alignment == TextAlignment::Right) {
    alignment = DWRITE_TEXT_ALIGNMENT_TRAILING;
  }
  if (FAILED(format->SetTextAlignment(alignment)) ||
      (!style.width && FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot set DirectWrite paragraph format" });
  }
  if (style.lineSpacing > 0) {
    const auto advance =
        metrics->ascent + metrics->descent + std::max(0.f, metrics->leading) + style.lineSpacing;
    if (FAILED(format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, advance, metrics->ascent))) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot set DirectWrite line spacing" });
    }
  }

  const auto count = static_cast<UINT32>(content.size());
  const auto limit = static_cast<float>(ImageLimits{}.dimension);
  const float width = style.width ? static_cast<float>(style.width) : limit;
  ComPtr<IDWriteTextLayout> layout;
  if (FAILED(factory->CreateTextLayout(content.data(), count, format.Get(), width, limit,
                                       layout.GetAddressOf()))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot create DirectWrite text layout" });
  }
  if (!coordinates.empty()) {
    ComPtr<IDWriteTextLayout4> variable;
    if (FAILED(layout.As(&variable)) ||
        FAILED(variable->SetFontAxisValues(coordinates.data(), static_cast<UINT32>(coordinates.size()),
                                           { 0, count }))) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "DirectWrite variable fonts unavailable" });
    }
  }
  ComPtr<IDWriteTextLayout1> spacing;
  const DWRITE_TEXT_RANGE whole{ 0, count };
  if (FAILED(layout.As(&spacing)) || FAILED(spacing->SetPairKerning(style.kerning, whole)) ||
      (style.letterSpacing && FAILED(spacing->SetCharacterSpacing(0, *style.letterSpacing, 0, whole)))) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "DirectWrite character spacing unavailable" });
  }
  ComPtr<IDWriteTypography> typography;
  if (FAILED(factory->CreateTypography(typography.GetAddressOf())) ||
      FAILED(typography->AddFontFeature(
          { DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, style.ligatures ? 1u : 0u })) ||
      FAILED(layout->SetTypography(typography.Get(), whole))) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "DirectWrite ligature controls unavailable" });
  }

  DWRITE_TEXT_METRICS measured{};
  if (FAILED(layout->GetMetrics(&measured)) || measured.lineCount == 0 || measured.lineCount > count + 1) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot measure DirectWrite lines" });
  }
  if (style.width && measured.width > width) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Text does not fit the requested width" });
  }
  const auto bounds =
      FitText(style.width ? width : measured.widthIncludingTrailingWhitespace, measured.height, style);
  if (!bounds) {
    return std::unexpected(bounds.error());
  }
  if (!style.width && FAILED(layout->SetMaxWidth(static_cast<float>(bounds->size.x)))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot set the measured paragraph width" });
  }

  std::vector<DWRITE_LINE_METRICS> lines(measured.lineCount);
  UINT32 actual{};
  if (FAILED(layout->GetLineMetrics(lines.data(), measured.lineCount, &actual)) ||
      actual != measured.lineCount) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot read DirectWrite line metrics" });
  }
  auto result = std::make_shared<DirectWriteLayout>(*bounds, *metrics, std::move(layout), std::move(lines),
                                                    text.empty() ? 0 : count, style.color);
  result->registration = std::move(registration);
  result->axes = std::move(axes);
  if (text.empty()) {
    return result;
  }
  ComPtr<Collector> collector;
  collector.Attach(new Collector(*result, factory));
  if (FAILED(result->layout->Draw(nullptr, collector.Get(), 0, 0))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot collect DirectWrite glyph runs" });
  }
  return result;
}
} // namespace dune::detail

namespace dune {
std::expected<std::optional<SystemFont>, Error> PickFont(const Window &owner) {
  using Microsoft::WRL::ComPtr;
  if (!owner.IsOpen()) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "PickFont requires a live window" });
  }
  const auto window = std::get<Win32Handle>(owner.Handle()).window;
  if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "PickFont requires the window thread" });
  }
  LOGFONTW selection{};
  CHOOSEFONTW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = window;
  dialog.lpLogFont = &selection;
  dialog.Flags = CF_SCREENFONTS | CF_FORCEFONTEXIST | CF_NOSIMULATIONS | CF_NOVERTFONTS | CF_TTONLY;
  if (!ChooseFontW(&dialog)) {
    if (const auto code = CommDlgExtendedError()) {
      return std::unexpected(
          Error{ ErrorCode::Platform, "ChooseFont failed with code " + std::to_string(code) });
    }
    return std::nullopt;
  }

  // Resolve the LOGFONT with the same engine used by LayoutText. The GDI name
  // can be localized, shortened or different from DirectWrite's family name.
  ComPtr<IDWriteFactory> factory;
  ComPtr<IDWriteGdiInterop> interop;
  ComPtr<IDWriteFont> font;
  ComPtr<IDWriteFontFamily> family;
  if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown **>(factory.GetAddressOf()))) ||
      FAILED(factory->GetGdiInterop(interop.GetAddressOf())) ||
      FAILED(interop->CreateFontFromLOGFONT(&selection, font.GetAddressOf())) ||
      font->GetSimulations() != DWRITE_FONT_SIMULATIONS_NONE ||
      FAILED(font->GetFontFamily(family.GetAddressOf()))) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "DirectWrite cannot select this GDI font" });
  }
  SystemFont result{ detail::FamilyName(*family.Get()), detail::FaceName(*font.Get()) };
  if (result.family.empty() || result.style.empty()) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Cannot read the selected font names" });
  }
  return result;
}
} // namespace dune
