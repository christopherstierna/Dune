#include "Internal.hpp"
#include "SystemFonts.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fontconfig/fontconfig.h>
#include <hb-ot.h>
#include <pango/pangocairo.h>
#include <pango/pangofc-font.h>
#include <pango/pangofc-fontmap.h>
#include <string>
#include <utility>
#include <vector>
#ifdef __linux__
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace dune::detail {
namespace {
template <class T, auto Destroy> struct Release {
  void operator()(T *value) const noexcept {
    Destroy(value);
  }
};
template <class T, auto Destroy> using Owned = std::unique_ptr<T, Release<T, Destroy>>;
template <class T> using Object = Owned<T, g_object_unref>;
using File = Owned<std::FILE, std::fclose>;
using Description = Owned<PangoFontDescription, pango_font_description_free>;

float Pixels(int value) {
  return static_cast<float>(value) / PANGO_SCALE;
}
int Units(float value) {
  return static_cast<int>(std::lround(value * PANGO_SCALE));
}

struct FontMap {
  // The font map and all of its layout objects must die before this file.
  File file;
  Object<PangoFontMap> map{ pango_cairo_font_map_new_for_font_type(CAIRO_FONT_TYPE_FT) };
  Description description;
  std::string path;

  std::expected<void, Error> Open(const TextStyle &style) {
    if (!map) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "PangoCairo needs its FreeType backend" });
    }
    if (!style.fontFace.empty()) {
      auto *family = pango_font_map_get_family(map.get(), std::string(style.fontName).c_str());
      auto *face = family ? pango_font_family_get_face(family, std::string(style.fontFace).c_str()) : nullptr;
      if (!face || pango_font_face_is_synthesized(face) ||
          style.fontName != pango_font_family_get_name(family) ||
          style.fontFace != pango_font_face_get_face_name(face)) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Requested system font face is unavailable" });
      }
      description.reset(pango_font_face_describe(face));
    } else if (style.fontData.empty()) {
      description.reset(pango_font_description_new());
      pango_font_description_set_family(description.get(), std::string(style.fontName).c_str());
    } else {
      auto result = MemoryFont(style);
      if (!result) {
        return result;
      }
    }
    pango_font_description_set_absolute_size(description.get(), style.pixelSize * PANGO_SCALE);
    if (!style.variations.empty()) {
      std::string coordinates;
      for (const auto &[tag, value] : style.variations) {
        if (!coordinates.empty()) {
          coordinates += ',';
        }
        coordinates += tag;
        coordinates += '=';
        std::array<char, 64> number{};
        auto end = std::to_chars(number.data(), number.data() + number.size(), value);
        if (end.ec != std::errc{}) {
          return std::unexpected(Error{ ErrorCode::InvalidArgument, "Cannot format font coordinate" });
        }
        coordinates.append(number.data(), end.ptr);
      }
      pango_font_description_set_variations(description.get(), coordinates.c_str());
    }
    return {};
  }

  std::expected<void, Error> MemoryFont(const TextStyle &style) {
    // Fontconfig takes a path, so expose an anonymous, close-on-exec file
    // through this process's descriptor directory. No global installation.
#ifdef __linux__
    const int fd = memfd_create("DuneFont", MFD_CLOEXEC);
    if (fd >= 0) {
      file.reset(fdopen(fd, "w+b"));
      if (!file) {
        close(fd);
      }
    }
    path = "/proc/self/fd/";
#else
    // Host validation of the Linux adapter on a Mac.
    file.reset(std::tmpfile());
    path = "/dev/fd/";
#endif
    if (!file ||
        std::fwrite(style.fontData.data(), 1, style.fontData.size(), file.get()) != style.fontData.size() ||
        std::fflush(file.get()) != 0 || std::fseek(file.get(), 0, SEEK_SET) != 0) {
      return std::unexpected(Error{ ErrorCode::Io, "Cannot prepare private font data" });
    }
    path += std::to_string(fileno(file.get()));
    Owned<FcConfig, FcConfigDestroy> config{ FcInitLoadConfigAndFonts() };
    if (!config || !FcConfigAppFontAddFile(config.get(), reinterpret_cast<const FcChar8 *>(path.c_str()))) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Fontconfig rejected memory font" });
    }
    auto *application = FcConfigGetFonts(config.get(), FcSetApplication);
    for (int i = 0; application && i < application->nfont; ++i) {
      auto *pattern = application->fonts[i];
      int index{};
      if (FcPatternGetInteger(pattern, FC_INDEX, 0, &index) != FcResultMatch ||
          static_cast<unsigned>(index) != style.faceIndex) {
        continue;
      }
      // A private family selects this exact face even if a different
      // version of the same family is installed on the user's system.
      Owned<FcPattern, FcPatternDestroy> selected{ FcPatternDuplicate(pattern) };
      if (!selected) {
        break;
      }
      constexpr auto family = "Dune Private Font";
      FcPatternDel(selected.get(), FC_FAMILY);
      FcPatternDel(selected.get(), FC_FAMILYLANG);
      if (!FcPatternAddString(selected.get(), FC_FAMILY, reinterpret_cast<const FcChar8 *>(family)) ||
          !FcFontSetAdd(application, selected.get())) {
        break;
      }
      description.reset(pango_fc_font_description_from_pattern(selected.release(), false));
      pango_font_description_set_family(description.get(), family);
      pango_fc_font_map_set_config(PANGO_FC_FONT_MAP(map.get()), config.get());
      return {};
    }
    return std::unexpected(Error{ ErrorCode::InvalidData, "Cannot select requested collection face" });
  }
};

FontMetrics Metrics(hb_font_t *font, float size) {
  int sx{}, sy{};
  hb_font_get_scale(font, &sx, &sy);
  const float scale = size / static_cast<float>(std::max(1, sy));
  const auto height = [&](hb_ot_metrics_tag_t metric, char fallback) {
    hb_position_t value{};
    if (!hb_ot_metrics_get_position(font, metric, &value)) {
      hb_codepoint_t glyph{};
      hb_glyph_extents_t extents{};
      if (hb_font_get_nominal_glyph(font, fallback, &glyph) &&
          hb_font_get_glyph_extents(font, glyph, &extents)) {
        value = extents.y_bearing;
      }
    }
    return value * scale;
  };
  hb_font_extents_t extents{};
  hb_font_get_h_extents(font, &extents);
  return { extents.ascender * scale, -extents.descender * scale, extents.line_gap * scale,
           height(HB_OT_METRICS_TAG_CAP_HEIGHT, 'H'), height(HB_OT_METRICS_TAG_X_HEIGHT, 'x') };
}

std::vector<FontAxis> Axes(hb_face_t *face) {
  auto count = hb_ot_var_get_axis_count(face);
  std::vector<hb_ot_var_axis_info_t> ranges(count);
  hb_ot_var_get_axis_infos(face, 0, &count, ranges.data());
  std::vector<FontAxis> axes;
  axes.reserve(count);
  for (const auto &range : ranges) {
    FontAxis axis{ {}, range.min_value, range.default_value, range.max_value };
    hb_tag_to_string(range.tag, axis.tag.data());
    axes.push_back(axis);
  }
  return axes;
}

template <class Draw> std::expected<Image, Error> PaintText(TextFrame bounds, Color color, Draw draw) {
  Owned<cairo_surface_t, cairo_surface_destroy> surface{ cairo_image_surface_create(
      CAIRO_FORMAT_A8, static_cast<int>(bounds.size.x), static_cast<int>(bounds.contentHeight)) };
  Owned<cairo_t, cairo_destroy> cr{ cairo_create(surface.get()) };
  cairo_set_source_rgba(cr.get(), 1, 1, 1, 1);
  draw(cr.get());
  cairo_surface_flush(surface.get());
  if (cairo_status(cr.get()) != CAIRO_STATUS_SUCCESS ||
      cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cairo glyph rendering failed" });
  }
  const auto *pixels = cairo_image_surface_get_data(surface.get());
  const auto stride = static_cast<unsigned>(cairo_image_surface_get_stride(surface.get()));
  Image image{ bounds.size };
  for (unsigned y = 0; y < bounds.contentHeight; ++y) {
    for (unsigned x = 0; x < bounds.size.x; ++x) {
      const auto coverage = pixels[y * stride + x];
      const auto alpha = static_cast<std::uint8_t>((coverage * color.a + 127) / 255);
      if (alpha) {
        image.Pixels()[(y + bounds.top) * bounds.size.x + x] = { color.r, color.g, color.b, alpha };
      }
    }
  }
  return image;
}

struct Paragraph final : TextEngine {
  FontMap fonts;
  Object<PangoLayout> layout;
  Color color;
  std::vector<float> baselines;
  std::vector<PangoFont *> faces; // Borrowed from immutable layout runs.

  Paragraph(TextFrame bounds, FontMetrics metrics, FontMap map, Object<PangoLayout> text, Color color)
      : TextEngine(bounds, metrics), fonts(std::move(map)), layout(std::move(text)), color(color) {}

  std::size_t Index(int offset) const {
    const auto &bytes = Indices().bytes;
    const auto it = std::lower_bound(bytes.begin(), bytes.end(), static_cast<unsigned>(offset));
    return std::min(static_cast<std::size_t>(it - bytes.begin()), bytes.size() - 1);
  }

  bool Collect(std::string_view text) {
    indices.emplace(text);
    Owned<PangoLayoutIter, pango_layout_iter_free> cursor{ pango_layout_get_iter(layout.get()) };
    PangoLayoutLine *previous = nullptr;
    do {
      auto *line = pango_layout_iter_get_line_readonly(cursor.get());
      if (line != previous) {
        previous = line;
        baselines.push_back(Pixels(pango_layout_iter_get_baseline(cursor.get())));
      }
      const auto *run = pango_layout_iter_get_run_readonly(cursor.get());
      if (!run) {
        continue;
      }
      auto *font = run->item->analysis.font;
      if (!font || static_cast<std::size_t>(run->glyphs->num_glyphs) > MaxGlyphs - glyphs.size()) {
        return false;
      }
      auto it = std::ranges::find(faces, font);
      const auto face = static_cast<unsigned>(it - faces.begin());
      if (it == faces.end()) {
        faces.push_back(font);
      }
      PangoRectangle logical{};
      pango_layout_iter_get_run_extents(cursor.get(), nullptr, &logical);
      float x = Pixels(logical.x);
      const float y = Pixels(pango_layout_iter_get_run_baseline(cursor.get())) + bounds.top;
      for (int i = 0; i < run->glyphs->num_glyphs; ++i) {
        const auto &info = run->glyphs->glyphs[i];
        const auto &g = info.geometry;
        if (info.glyph != PANGO_GLYPH_EMPTY) {
          PangoRectangle ink{};
          pango_font_get_glyph_extents(font, info.glyph, &ink, nullptr);
          const auto offset = run->item->offset + run->glyphs->log_clusters[i];
          if (static_cast<std::size_t>(offset) >= text.size()) {
            x += Pixels(g.width);
            continue; // Private terminal line marker.
          }
          glyphs.push_back({ info.glyph,
                             face,
                             Index(offset),
                             static_cast<unsigned>(baselines.size() - 1),
                             { x + Pixels(g.x_offset), y + Pixels(g.y_offset) },
                             { Pixels(g.width), 0 },
                             { Pixels(ink.x), Pixels(ink.y), Pixels(ink.width), Pixels(ink.height) } });
        }
        x += Pixels(g.width);
      }
    } while (pango_layout_iter_next_run(cursor.get()));
    return !baselines.empty();
  }

  std::size_t LineCount() const override {
    return baselines.size();
  }

  void CollectGeometry(TextGeometry &map) const override {
    const auto *text = pango_layout_get_text(layout.get());
    Owned<PangoLayoutIter, pango_layout_iter_free> cursor{ pango_layout_get_iter(layout.get()) };
    do {
      PangoRectangle box{};
      auto *line = pango_layout_iter_get_line_readonly(cursor.get());
      pango_layout_iter_get_line_extents(cursor.get(), nullptr, &box);
      const auto baseline = Pixels(pango_layout_iter_get_baseline(cursor.get())) + bounds.top;
      map.Line(static_cast<unsigned>(line->start_index), Pixels(box.x), Pixels(box.y) + bounds.top,
               Pixels(box.height), baseline);
    } while (pango_layout_iter_next_line(cursor.get()));

    cursor.reset(pango_layout_get_iter(layout.get()));
    do {
      const auto *run = pango_layout_iter_get_run_readonly(cursor.get());
      const int i = pango_layout_iter_get_index(cursor.get());
      if (!run || i < 0 || static_cast<std::size_t>(i) >= source.size()) {
        continue;
      }
      PangoRectangle box{};
      pango_layout_iter_get_char_extents(cursor.get(), &box);
      const auto left = Pixels(box.x);
      const auto right = left + Pixels(box.width);
      const bool rtl = (run->item->analysis.level & 1) != 0;
      const auto end = g_utf8_next_char(text + i) - text;
      map.Edge(static_cast<unsigned>(i), false, rtl ? right : left);
      map.Edge(static_cast<std::size_t>(end), true, rtl ? left : right);
    } while (pango_layout_iter_next_char(cursor.get()));
  }

  std::optional<std::size_t> HitTest(Vector2f point) const override {
    int index{}, trailing{};
    pango_layout_xy_to_index(layout.get(), Units(point.x), Units(point.y), &index, &trailing);
    const auto *start = pango_layout_get_text(layout.get());
    const auto *end = g_utf8_offset_to_pointer(start + index, trailing);
    return Index(static_cast<int>(end - start));
  }

  std::optional<Vector2f> CharacterPosition(std::size_t index) const override {
    const auto &bytes = Indices().bytes;
    if (index >= bytes.size()) {
      return {};
    }
    int line{};
    pango_layout_index_to_line_x(layout.get(), static_cast<int>(bytes[index]), false, &line, nullptr);
    if (line < 0 || static_cast<std::size_t>(line) >= baselines.size()) {
      return {};
    }
    PangoRectangle strong{};
    pango_layout_get_caret_pos(layout.get(), static_cast<int>(bytes[index]), &strong, nullptr);
    return Vector2f{ Pixels(strong.x), baselines[line] };
  }

  std::expected<Image, Error> Rasterize() const override {
    return PaintText(bounds, color, [&](auto *cr) { pango_cairo_show_layout(cr, layout.get()); });
  }

  std::expected<Image, Error> Mask(const GlyphMetrics &glyph, Size2u size, Vector2f origin) const override {
    return PaintText({ size, size.y, 0 }, Color::White, [&](auto *cr) {
      Owned<PangoGlyphString, pango_glyph_string_free> single{ pango_glyph_string_new() };
      pango_glyph_string_set_size(single.get(), 1);
      single->glyphs[0] = {};
      single->glyphs[0].glyph = glyph.id;
      single->log_clusters[0] = 0;
      cairo_move_to(cr, origin.x, origin.y);
      pango_cairo_show_glyph_string(cr, faces[glyph.face], single.get());
    });
  }
};
} // namespace

std::expected<void, Error> EnumerateFonts(FontCatalog &catalog) {
  Object<PangoFontMap> map{ pango_cairo_font_map_new_for_font_type(CAIRO_FONT_TYPE_FT) };
  if (!map) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "PangoCairo needs its FreeType backend" });
  }
  PangoFontFamily **families{};
  int familyCount{};
  pango_font_map_list_families(map.get(), &families, &familyCount);
  Owned<PangoFontFamily *, g_free> releaseFamilies{ families };
  for (int i = 0; i < familyCount; ++i) {
    PangoFontFace **faces{};
    int faceCount{};
    pango_font_family_list_faces(families[i], &faces, &faceCount);
    Owned<PangoFontFace *, g_free> releaseFaces{ faces };
    for (int face = 0; face < faceCount; ++face) {
      if (pango_font_face_is_synthesized(faces[face])) {
        continue;
      }
      auto added =
          catalog.Add(pango_font_family_get_name(families[i]), pango_font_face_get_face_name(faces[face]));
      if (!added) {
        return added;
      }
    }
  }
  return {};
}

std::expected<std::shared_ptr<TextEngine>, Error> ShapeText(std::string_view text, TextStyle style) {
  FontMap fonts;
  if (auto result = fonts.Open(style); !result) {
    return std::unexpected(result.error());
  }
  Object<PangoContext> context{ pango_font_map_create_context(fonts.map.get()) };
  pango_context_set_round_glyph_positions(context.get(), false);
  Owned<cairo_font_options_t, cairo_font_options_destroy> options{ cairo_font_options_create() };
  cairo_font_options_set_hint_metrics(options.get(), CAIRO_HINT_METRICS_OFF);
  cairo_font_options_set_antialias(options.get(), CAIRO_ANTIALIAS_GRAY);
  pango_cairo_context_set_font_options(context.get(), options.get());
  Object<PangoFont> primary{ pango_context_load_font(context.get(), fonts.description.get()) };
  if (!primary) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "No primary Pango font" });
  }
  if (!style.fontData.empty()) {
    auto *pattern = pango_fc_font_get_pattern(PANGO_FC_FONT(primary.get()));
    FcChar8 *file{};
    int index{};
    if (!pattern || FcPatternGetString(pattern, FC_FILE, 0, &file) != FcResultMatch ||
        fonts.path != reinterpret_cast<const char *>(file) ||
        FcPatternGetInteger(pattern, FC_INDEX, 0, &index) != FcResultMatch ||
        static_cast<unsigned>(index) != style.faceIndex) {
      return std::unexpected(
          Error{ ErrorCode::InvalidData, "Fontconfig substituted a different private face" });
    }
  }
  auto *font = pango_font_get_hb_font(primary.get());
  auto axes = Axes(hb_font_get_face(font));
  if (auto result = CheckAxes(axes, style.variations); !result) {
    return std::unexpected(result.error());
  }
  const auto metrics = Metrics(font, style.pixelSize);
  Object<PangoLayout> layout{ pango_layout_new(context.get()) };
  pango_layout_set_font_description(layout.get(), fonts.description.get());
  // Pango normally omits the empty line after a terminal line separator.
  if (text.ends_with("\u2028")) {
    const auto marked = std::string(text) + "\u200b";
    pango_layout_set_text(layout.get(), marked.data(), static_cast<int>(marked.size()));
  } else {
    pango_layout_set_text(layout.get(), text.empty() ? "" : text.data(), static_cast<int>(text.size()));
  }
  pango_layout_set_spacing(layout.get(), Units(style.lineSpacing));
  if (style.width) {
    pango_layout_set_width(layout.get(), static_cast<int>(style.width) * PANGO_SCALE);
    pango_layout_set_wrap(layout.get(), PANGO_WRAP_WORD_CHAR);
  }
  Owned<PangoAttrList, pango_attr_list_unref> attributes{ pango_attr_list_new() };
  if (style.letterSpacing) {
    pango_attr_list_insert(attributes.get(), pango_attr_letter_spacing_new(Units(*style.letterSpacing)));
  }
  const auto features =
      std::string(style.kerning ? "kern=1," : "kern=0,") + (style.ligatures ? "liga=1" : "liga=0");
  pango_attr_list_insert(attributes.get(), pango_attr_font_features_new(features.c_str()));
  pango_layout_set_attributes(layout.get(), attributes.get());
  pango_layout_set_alignment(layout.get(), style.alignment == TextAlignment::Center  ? PANGO_ALIGN_CENTER
                                           : style.alignment == TextAlignment::Right ? PANGO_ALIGN_RIGHT
                                                                                     : PANGO_ALIGN_LEFT);
  PangoRectangle logical{};
  pango_layout_get_extents(layout.get(), nullptr, &logical);
  if (style.width && logical.width > static_cast<int>(style.width) * PANGO_SCALE) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Text exceeds the requested width" });
  }
  auto bounds = FitText(Pixels(logical.width), Pixels(logical.height), style);
  if (!bounds) {
    return std::unexpected(bounds.error());
  }
  auto paragraph =
      std::make_shared<Paragraph>(*bounds, metrics, std::move(fonts), std::move(layout), style.color);
  paragraph->axes = std::move(axes);
  if (!paragraph->Collect(text)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Pango glyph budget exceeded" });
  }
  return paragraph;
}
} // namespace dune::detail
