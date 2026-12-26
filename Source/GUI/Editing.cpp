#include "State.hpp"

namespace dune {
namespace {
using detail::TextLimit;

// Replay without a text backend uses one cell per extended grapheme.
// The renderer supplies visual positions and multiple selection fragments for bidi runs.
class CellLayout final : public GUITextLayout {
  struct Stop {
    std::size_t offset;
    Point2f point;
  };
  std::vector<Stop> stops;
  Size2f size;
  float cell, line;

  std::size_t Index(std::size_t offset) const {
    auto it = std::ranges::lower_bound(stops, offset, {}, &Stop::offset);
    return it == stops.end() ? stops.size() - 1 : static_cast<std::size_t>(it - stops.begin());
  }

public:
  CellLayout(std::string_view text, const GUIFont &font)
      : cell(font.size * .59f), line(std::ceil(font.size * 1.25f)) {
    Point2f point{};
    for (std::size_t i = 0; i < text.size(); i = NextGrapheme(text, i)) {
      const bool newline = text[i] == '\n' || text[i] == '\r';
      if (!newline && font.width > 0 && point.x > 0 && point.x + cell > font.width) {
        point = { 0, point.y + line };
      }
      stops.push_back({ i, point });
      if (newline) {
        point = { 0, point.y + line };
      } else {
        point.x += cell;
        size.x = std::max(size.x, point.x);
      }
    }
    stops.push_back({ text.size(), point });
    size.y = point.y + line;
  }
  Size2f Size() const override {
    return size;
  }
  GUICaret Hit(Point2f point) const override {
    const float top = std::clamp(std::floor(point.y / line) * line, 0.f, size.y - line);
    auto it = std::ranges::lower_bound(stops, top, {}, [](const Stop &stop) { return stop.point.y; });
    if (it == stops.end()) {
      return { stops.back().offset };
    }
    while (it + 1 != stops.end() && (it + 1)->point.y == top && it->point.x + cell * .5f < point.x) {
      ++it;
    }
    return { it->offset };
  }
  Rectf Caret(GUICaret position) const override {
    auto p = stops[Index(position.offset)].point;
    return { p.x, p.y, 1, line };
  }
  GUICaret Move(GUICaret position, bool right) const override {
    auto i = Index(position.offset);
    if (right && i + 1 < stops.size()) {
      ++i;
    } else if (!right && i) {
      --i;
    }
    return { stops[i].offset };
  }
  std::vector<Rectf> Selection(std::size_t a, std::size_t b) const override {
    std::vector<Rectf> rects;
    const auto end = Index(std::max(a, b));
    for (auto i = Index(std::min(a, b)); i < end; ++i) {
      auto point = stops[i].point;
      if (rects.empty() || point.y != rects.back().y) {
        rects.push_back({ point.x, point.y, cell, line });
      } else {
        rects.back().width += cell;
      }
    }
    return rects;
  }
};

// Native line boxes can leave a hairline of leading between adjacent selected rows.
// Extend each fragment to the next row without filling gaps within bidirectional text.
void JoinSelectionRows(std::vector<Rectf> &spans) {
  float nextTop = 0;
  for (auto i = spans.size(); i > 1; --i) {
    auto &span = spans[i - 2];
    if (span.y != spans[i - 1].y) {
      nextTop = spans[i - 1].y;
    }
    const float gap = nextTop - span.y - span.height;
    if (gap > 0 && gap <= 1.f) {
      span.height = nextTop - span.y;
    }
  }
}

bool Numeric(std::string_view s) {
  bool digits = false, decimal = false, exponent = false;
  for (std::size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (c >= '0' && c <= '9') {
      digits = true;
      continue;
    }
    if ((c == '+' || c == '-') && (i == 0 || s[i - 1] == 'e' || s[i - 1] == 'E')) {
      continue;
    }
    if (c == '.' && !decimal && !exponent) {
      decimal = true;
      continue;
    }
    if ((c == 'e' || c == 'E') && !exponent && digits) {
      exponent = true;
      continue;
    }
    return false;
  }
  return true;
}
bool Allowed(std::string_view text, GUIField field) {
  return text.size() <= TextLimit && text.find('\0') == std::string_view::npos &&
         (field == GUIField::Multiline || text.find_first_of("\r\n") == std::string_view::npos) &&
         (field != GUIField::Numeric || Numeric(text));
}

struct DisplayText {
  std::string masked;
  std::vector<std::size_t> offsets;
  std::string_view text;
  explicit DisplayText(std::string_view source, bool secret) : text(source) {
    if (secret) {
      for (std::size_t i = 0; i < source.size(); i = NextGrapheme(source, i)) {
        offsets.push_back(i);
        masked += '*';
      }
      offsets.push_back(source.size());
      text = masked;
    }
  }
  std::size_t Visible(std::size_t offset) const {
    return offsets.empty()
               ? offset
               : static_cast<std::size_t>(std::ranges::lower_bound(offsets, offset) - offsets.begin());
  }
  std::size_t Original(std::size_t offset) const {
    return offsets.empty() ? offset : offsets[std::min(offset, offsets.size() - 1)];
  }
};
} // namespace

std::shared_ptr<const GUITextLayout> detail::GUIState::Layout(std::string_view text, const GUIPalette &p,
                                                              float width) {
  Require(Extent(width) && text.size() <= TextLimit && ValidUtf8(text, false),
          "Invalid GUI text or wrap width");
  GUIFont font{ p.font, p.fontSize, width, input.scale };
  if (input.text) {
    auto layout = input.text->Layout(text, font);
    if (layout && *layout) {
      return *layout;
    }
    ErrorOnce(layout ? Error{ ErrorCode::InvalidState, "Missing GUI text layout" } : layout.error());
  }
  return std::make_shared<CellLayout>(text, font);
}

GUIEdit GUIContext::TextField(std::string_view label, TextBuffer &buffer, GUIField field,
                              std::string_view placeholder, GUIOptions options) {
  using detail::Kind;
  const bool secret = field == GUIField::Password;
  const bool multiline = field == GUIField::Multiline;
  detail::Require(field >= GUIField::SingleLine && field <= GUIField::Password &&
                      placeholder.size() <= TextLimit && detail::ValidUtf8(placeholder, false),
                  "Invalid field type or placeholder");
  auto &s = *state;
  auto item = s.Interact(label,
                         secret                      ? GUIRole::Password
                         : field == GUIField::Search ? GUIRole::Search
                                                     : GUIRole::TextField,
                         options, GUIAction::Focus, multiline ? 122.f : 0.f);
  const auto &p = item.style;
  s.hits[item.hit].wheel = item.focused && multiline;
  const float scale = s.input.scale;
  const float edge = detail::PixelStroke(std::max(p.borderWidth, p.highContrast ? 3.f : 2.f), scale);
  auto inner = detail::Inset(detail::PixelRect(item.rect, scale), std::max(p.padding.x, edge), edge);
  const auto left = inner.x;
  const float icon = std::min({ 14.f, inner.width, inner.height });
  if (field == GUIField::Search) {
    inner.x += icon + p.gap;
    inner.width = std::max(0.f, inner.width - icon - p.gap);
  }
  inner = detail::PixelRect(inner, scale);
  const float wrap = multiline ? inner.width : 0;
  // Keep full lines inside the focus stroke when a compact field can fit them by
  // reducing its vertical padding. Longer documents keep a padded scrolling viewport.
  const auto viewport = [&](float height) {
    if (!multiline) {
      return inner;
    }
    const float minimum = height <= item.rect.height ? height : detail::LineHeight(p);
    const float space = std::floor((inner.height - minimum) * .5f * scale) / scale;
    const float pad = std::clamp(space, 0.f, std::max(0.f, p.padding.y - edge));
    return detail::PixelRect(detail::Inset(inner, 0, pad), scale);
  };
  // Match the pixel origin of the text texture for both pointer hits and decoration.
  const auto snap = [scale](float value) { return std::round(value * scale) / scale; };
  const auto originFor = [&](Rectf area, float height) {
    const auto scroll = item.focused ? s.textScroll : Point2f{};
    const float y = multiline ? area.y - scroll.y : area.y + (area.height - height) * .5f;
    return Point2f{ snap(area.x - scroll.x), snap(y) };
  };
  if (!Allowed(buffer.Text(), field)) {
    s.ErrorOnce(Error{ buffer.Text().size() > TextLimit ? ErrorCode::LimitExceeded : ErrorCode::InvalidData,
                       "Document is unsuitable for the GUI field" });
    return {};
  }
  const auto before = item.events.empty() ? std::string{} : std::string(buffer.Text());
  GUIEdit result;
  if (item.focused && s.editor != item.id) {
    s.textInput.Cancel();
    s.editor = item.id;
    s.upstream = false;
    s.textScroll = {};
    s.scrollByWheel = false;
  }
  TextInput temporary;
  auto &input = item.focused ? s.textInput : temporary;
  for (const auto *event : item.events) {
    if (event->kind == Kind::Wheel && multiline && item.focused) {
      s.textScroll.y = std::max(0.f, s.textScroll.y - event->delta.y);
      s.scrollByWheel = true;
      continue;
    }
    if (event->kind != Kind::Key || event->key.pressed) {
      s.scrollByWheel = false;
    }
    const auto selection = buffer.Selection();
    const auto &key = event->key;
    const bool pointer =
        event->kind == Kind::Press || ((event->kind == Kind::Move || event->kind == Kind::Release) &&
                                       (item.held || item.released || item.pressed));
    const bool navigation =
        event->kind == Kind::Key && key.pressed && input.Preedit().empty() &&
        !(key.modifiers.Contains(Modifier::Control) || key.modifiers.Contains(Modifier::Alt) ||
          key.modifiers.Contains(Modifier::Super)) &&
        (key.key == Key::Left || key.key == Key::Right || key.key == Key::Up || key.key == Key::Down ||
         key.key == Key::Home || key.key == Key::End);
    if (pointer || navigation) {
      DisplayText shown{ buffer.Text(), secret };
      auto layout = s.Layout(shown.text, p, wrap);
      GUICaret caret{ shown.Visible(selection.caret), s.upstream };
      bool extend = key.modifiers.Contains(Modifier::Shift);
      if (pointer) {
        input.Cancel();
        const auto height = layout->Size().y;
        caret = layout->Hit(event->point - originFor(viewport(height), height));
        extend = event->kind != Kind::Press;
      } else if (key.key == Key::Left || key.key == Key::Right) {
        const bool right = key.key == Key::Right;
        if (!extend && !selection.Empty()) {
          caret = { shown.Visible(right ? selection.End() : selection.Begin()) };
        } else {
          caret = layout->Move(caret, right);
        }
      } else {
        const auto bar = layout->Caret(caret);
        auto point = detail::Center(bar);
        if (key.key == Key::Home) {
          point.x = 0;
        }
        if (key.key == Key::End) {
          point.x = layout->Size().x;
        }
        if (key.key == Key::Up) {
          point.y -= bar.height;
        }
        if (key.key == Key::Down) {
          point.y += bar.height;
        }
        caret = layout->Hit(point);
      }
      const auto offset = shown.Original(caret.offset);
      if (auto selected = buffer.Select(extend ? selection.anchor : offset, offset); !selected) {
        s.ErrorOnce(selected.error());
      }
      s.upstream = caret.upstream;
      continue;
    }
    if (event->kind != Kind::Text && event->kind != Kind::Key) {
      continue;
    }
    const auto &original = s.input.events[event->index];
    if (event->kind == Kind::Key && key.pressed && input.Preedit().empty()) {
      if (key.key == Key::Tab) {
        continue;
      }
      if (!multiline && (key.key == Key::Enter || key.key == Key::KeypadEnter)) {
        result.submitted = !key.repeated;
        continue;
      }
      if (secret && key.modifiers.Contains(Modifier::Primary) && (key.key == Key::C || key.key == Key::X)) {
        continue;
      }
    }
    auto commit = [&](std::string_view value) {
      if (value.empty()) {
        return;
      }
      if (value.size() > TextLimit - (buffer.Text().size() - (selection.End() - selection.Begin()))) {
        s.ErrorOnce(Error{ ErrorCode::LimitExceeded, "GUI field exceeds 1 MiB" });
        return;
      }
      if (!detail::ValidUtf8(value, false)) {
        s.ErrorOnce(Error{ ErrorCode::InvalidData, "Invalid GUI field input" });
        return;
      }
      if ((!multiline && value.find_first_of("\r\n") != std::string_view::npos) ||
          (field == GUIField::Numeric &&
           !Numeric(std::string(buffer.Text())
                        .replace(selection.Begin(), selection.End() - selection.Begin(), value)))) {
        return;
      }
      if (auto inserted = buffer.Insert(value); !inserted) {
        s.ErrorOnce(inserted.error());
      }
    };
    if (const auto *text = original.GetIf<EventText>()) {
      if (text->text.size() != 1 ||
          (static_cast<unsigned char>(text->text.front()) >= 32 && text->text.front() != 127)) {
        input.Cancel();
        commit(text->text);
      }
    } else if (Shortcut{ Key::V, Modifier::Primary }.Matches(key) && input.Preedit().empty()) {
      if (s.input.clipboard) {
        commit(*s.input.clipboard);
      } else {
        auto pasted = ClipboardText();
        if (pasted) {
          commit(*pasted);
        } else {
          s.ErrorOnce(pasted.error());
        }
      }
    } else if (s.input.clipboard && input.Preedit().empty() &&
               (Shortcut{ Key::C, Modifier::Primary }.Matches(key) ||
                Shortcut{ Key::X, Modifier::Primary }.Matches(key))) {
      if (!selection.Empty()) {
        *s.input.clipboard = buffer.SelectedText();
        if (key.key == Key::X) {
          if (field == GUIField::Numeric &&
              !Numeric(
                  std::string(buffer.Text()).erase(selection.Begin(), selection.End() - selection.Begin()))) {
            continue;
          }
          if (auto removed = buffer.Insert({}); !removed) {
            s.ErrorOnce(removed.error());
          }
        }
      }
    } else {
      // Deletion, undo and redo can invalidate a numeric prefix or restore an older, larger document.
      const bool check =
          event->kind == Kind::Key && key.pressed &&
          ((key.modifiers.Contains(Modifier::Primary) && (key.key == Key::Z || key.key == Key::Y)) ||
           (field == GUIField::Numeric &&
            (key.key == Key::Delete || key.key == Key::Backspace || key.key == Key::X)) ||
           (multiline && (key.key == Key::Enter || key.key == Key::KeypadEnter)));
      std::optional<TextBuffer> trial;
      if (check) {
        trial.emplace(buffer);
      }
      auto handled = input.Handle(check ? *trial : buffer, original);
      if (!handled) {
        s.ErrorOnce(handled.error());
      } else if (check && *handled && Allowed(trial->Text(), field)) {
        buffer = std::move(*trial);
      }
    }
    s.upstream = false;
  }
  result.changed = !item.events.empty() && before != buffer.Text();
  s.redraw |= result.changed;
  s.Describe(item, secret ? std::string_view{} : buffer.Text());
  const auto fill = item.disabled ? p.disabled : p.surface;
  s.Control(item, fill, p.border);
  if (item.clip.Empty() || inner.Empty()) {
    return result;
  }
  if (field == GUIField::Search) {
    const auto ink = item.disabled ? p.disabledText : p.secondary;
    const float unit = icon / 14;
    Rectf glass{ left, detail::Center(inner).y - icon * .5f, 10 * unit, 10 * unit };
    s.Oval(glass, ink);
    s.Oval(detail::Inset(glass, 1.5f * unit, 1.5f * unit), fill);
    s.Line({ left + 8 * unit, glass.y + 8 * unit }, { left + 13 * unit, glass.y + 13 * unit }, 1.6f * unit,
           ink);
  }
  const auto selection = buffer.Selection();
  const auto preedit = input.Preedit();
  std::string composed;
  auto contents = buffer.Text();
  std::size_t cursor = selection.caret;
  if (preedit.size() > TextLimit - (contents.size() - (selection.End() - selection.Begin()))) {
    s.ErrorOnce(Error{ ErrorCode::LimitExceeded, "GUI field and composition exceed 1 MiB" });
  } else if (!preedit.empty()) {
    composed = contents;
    composed.replace(selection.Begin(), selection.End() - selection.Begin(), preedit);
    contents = composed;
    cursor = selection.Begin() + preedit.size();
  }
  DisplayText shown{ contents, secret };
  auto layout = s.Layout(shown.text, p, wrap);
  const auto size = layout->Size();
  const auto area = viewport(size.y);
  auto caret = layout->Caret({ shown.Visible(cursor), s.upstream });
  caret.width = detail::PixelStroke(std::max(1.f, caret.width), scale);
  if (item.focused) {
    for (unsigned i = 0; i < (multiline ? 2u : 1u); ++i) {
      const float start = i ? caret.y : caret.x;
      const float extent = i ? caret.height : caret.width;
      const float available = i ? area.height : area.width;
      if (!i || !s.scrollByWheel) {
        const float minimum = std::max(0.f, start + extent - available);
        s.textScroll[i] = std::clamp(s.textScroll[i], minimum, std::max(start, minimum));
      }
      const float content = i ? size.y : size.x + caret.width;
      s.textScroll[i] = std::min(s.textScroll[i], std::max(0.f, content - available));
    }
  }
  const auto origin = originFor(area, size.y);
  const auto mask = detail::Clip(item.clip, area);
  if (contents.empty()) {
    auto hint = area;
    if (multiline) {
      hint.height = std::min(hint.height, size.y);
    }
    s.Text(placeholder, hint, p, item.disabled ? p.disabledText : p.secondary);
  } else {
    s.Run(shown.text, origin, mask, p, item.disabled ? p.disabledText : p.text, wrap);
  }
  if (item.focused) {
    // Round endpoints together so a highlight, its selected ink and the adjacent caret
    // share one physical edge. Clip afterwards, just like the underlying text run.
    const auto highlight = [&](Rectf r, Color color) {
      r.x += origin.x;
      r.y += origin.y;
      const auto box = detail::PixelRect(r, scale);
      auto visible = detail::Clip(box, mask);
      if (!visible.Empty()) {
        s.Add({ .bounds = box, .clip = mask, .color = color });
      }
      return visible;
    };
    const bool composing = !preedit.empty() && !composed.empty();
    auto spans = layout->Selection(shown.Visible(selection.Begin()),
                                   shown.Visible(composing ? cursor : selection.End()));
    if (multiline && !composing) {
      JoinSelectionRows(spans);
    }
    for (auto rect : spans) {
      if (composing) {
        const auto thickness = std::min(rect.height, 2.f);
        rect.y += rect.height - thickness;
        rect.height = thickness;
      }
      rect = highlight(rect, composing ? p.accent : p.selection);
      if (!composing && !rect.Empty()) {
        s.Run(shown.text, origin, rect, p, p.selectedText, wrap);
      }
    }
    const auto bar = highlight(caret, p.focused);
    if (!bar.Empty()) {
      s.candidate = bar;
    }
  }
  return result;
}
} // namespace dune
