#include "State.hpp"

#include <charconv>

namespace dune {
namespace {
std::string Number(float value) {
  char buffer[48];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general, 5);
  return std::string(buffer, result.ptr);
}
Color Ink(const detail::Item &item) {
  return item.disabled ? item.style.disabledText : item.style.text;
}
void CheckRange(float value, float minimum, float maximum) {
  detail::Require(std::isfinite(value) && maximum > minimum && std::isfinite(maximum - minimum),
                  "Invalid GUI numeric range");
}
constexpr auto Adjust = Flags{ GUIAction::Focus } | GUIAction::Increment | GUIAction::Decrement;
} // namespace

namespace detail {
void GUIState::Add(GUIDraw draw) {
  const auto &group = Current();
  draw.clip = Clip(group.clip, draw.clip);
  if (draw.clip.Empty() || ((draw.kind == GUIDrawKind::Rectangle || draw.kind == GUIDrawKind::Ellipse ||
                             draw.kind == GUIDrawKind::Image) &&
                            Clip(draw.bounds, draw.clip).Empty())) {
    return;
  }
  draw.layer = group.layer;
  draw.color = Alpha(draw.color, group.opacity);
  if (draw.color.a) {
    draws.push_back(std::move(draw));
  }
}
void GUIState::Box(Rectf bounds, Color color, float radius) {
  if (!bounds.Empty()) {
    Add({ .bounds = bounds,
          .clip = Current().clip,
          .color = color,
          .radius = std::min({ radius, bounds.width * .5f, bounds.height * .5f }) });
  }
}
void GUIState::Oval(Rectf bounds, Color color) {
  if (!bounds.Empty()) {
    Add({ .kind = GUIDrawKind::Ellipse, .bounds = bounds, .clip = Current().clip, .color = color });
  }
}
void GUIState::Line(Point2f a, Point2f b, float width, Color color) {
  if (width > 0) {
    Add({ .kind = GUIDrawKind::Line,
          .clip = Current().clip,
          .color = color,
          .radius = width,
          .points = { a, b } });
  }
}
void GUIState::Border(Rectf r, Color color, float thickness) {
  if (r.Empty()) {
    return;
  }
  const float t = std::min({ thickness, r.width * .5f, r.height * .5f });
  Box({ r.x, r.y, r.width, t }, color);
  Box({ r.x, r.y + r.height - t, r.width, t }, color);
  Box({ r.x, r.y + t, t, r.height - 2 * t }, color);
  Box({ r.x + r.width - t, r.y + t, t, r.height - 2 * t }, color);
}
void GUIState::FrameBox(Rectf rect, Color fill, Color edge, float radius, float width,
                        std::optional<Rectf> clip) {
  // Snap the outside once. Derive both inner edges from the same physical stroke width.
  rect = PixelRect(rect, input.scale);
  if (rect.Empty()) {
    return;
  }
  radius = std::min({ radius, rect.width * .5f, rect.height * .5f });
  if (width > 0 && edge != fill) {
    const float stroke = PixelStroke(width, input.scale);
    Add({ .bounds = rect, .clip = clip.value_or(Current().clip), .color = edge, .radius = radius });
    rect = Inset(rect, stroke, stroke);
    radius = std::max(0.f, radius - stroke);
  }
  if (!rect.Empty()) {
    Add({ .bounds = rect, .clip = clip.value_or(Current().clip), .color = fill, .radius = radius });
  }
}
void GUIState::Surface(Rectf rect, const GUIPalette &style) {
  if (!rect.Empty() && style.shadow > 0) {
    auto shade = Inset(rect, -style.shadow * .5f, -style.shadow * .5f);
    shade.y += style.shadow;
    Box(shade, { 15, 23, 42, 16 }, style.radius + style.shadow);
  }
  FrameBox(rect, style.surface, style.border, style.radius, style.borderWidth);
}
void GUIState::Control(const Item &item, Color fill, Color border) {
  const auto &p = item.style;
  const float focus = item.disabled ? 0.f : item.focus;
  const float width = std::max(p.borderWidth, focus * (p.highContrast ? 3.f : 2.f));
  FrameBox(item.rect, fill, Lerp(border, p.focused, focus), p.radius, width);
}
void GUIState::Paint(const Item &item, bool selected) {
  ButtonFace(item, GUIButtonStyle::Default, selected);
}
void GUIState::Run(std::string_view text, Point2f position, Rectf clip, const GUIPalette &p, Color color,
                   float width) {
  if (!text.empty() && !clip.Empty()) {
    // A selected document can have hundreds of separately clipped highlights. Keep one stable copy.
    if (textRuns.empty() || textRuns.back() != text) {
      textRuns.emplace_back(text);
    }
    Add({ .kind = GUIDrawKind::Text,
          .bounds = { position.x, position.y, clip.width, clip.height },
          .clip = clip,
          .color = color,
          .text = textRuns.back(),
          .font = { p.font, p.fontSize, width, input.scale } });
  }
}
void GUIState::Text(std::string_view text, Rectf rect, const GUIPalette &style, Color color, GUIAlign align,
                    bool wrap, bool underline) {
  if (text.empty() || Clip(rect, Current().clip).Empty()) {
    return;
  }
  const float width = wrap ? rect.width : 0;
  auto size = Layout(text, style, width)->Size();
  std::string shortened;
  if (!wrap && size.x > rect.width) {
    // Keep the full label in the accessibility snapshot. Never cut a joined emoji or combining sequence.
    constexpr std::string_view dots = "…";
    if (Layout(dots, style)->Size().x > rect.width) {
      return;
    }
    std::vector<std::size_t> stops{ 0 };
    for (auto next = NextGrapheme(text, 0); next < text.size() && next <= TextLimit - dots.size();
         next = NextGrapheme(text, next)) {
      stops.push_back(next);
    }
    auto measure = [&](std::size_t index) {
      shortened.assign(text.substr(0, stops[index]));
      shortened += dots;
      return Layout(shortened, style)->Size();
    };
    std::size_t first = 0, end = stops.size();
    while (end - first > 1) {
      const auto mid = first + (end - first) / 2;
      if (measure(mid).x <= rect.width) {
        first = mid;
      } else {
        end = mid;
      }
    }
    size = measure(first);
    text = shortened;
  }
  float x = rect.x;
  if (align == GUIAlign::Center) {
    x += std::max(0.f, (rect.width - size.x) * .5f);
  }
  if (align == GUIAlign::End) {
    x += std::max(0.f, rect.width - size.x);
  }
  const float y = rect.y + std::max(0.f, (rect.height - size.y) * .5f);
  Run(text, { x, y }, rect, style, color, width);
  if (underline) {
    const auto stroke = PixelStroke(1, input.scale);
    const auto bottom = std::min(y + size.y, rect.y + rect.height);
    Add({ .bounds = PixelRect({ x, bottom - stroke, size.x, stroke }, input.scale),
          .clip = rect,
          .color = color });
  }
}

bool GUIState::Toggle(std::string_view label, bool &value, GUIRole role, const GUIOptions &options) {
  auto item = Interact(label, role, options);
  if (item.activated) {
    value = role == GUIRole::Radio || !value;
  }
  Describe(item, value ? "On" : "Off", value);
  if (item.clip.Empty()) {
    return item.activated;
  }
  const auto &p = item.style;
  const auto rect = item.rect;
  const bool sw = role == GUIRole::Switch;
  const bool radio = role == GUIRole::Radio;
  const float aspect = sw ? 1.8f : 1.f;
  const float inset = std::min({ 3.f, rect.width * .1f, rect.height * .1f });
  const float side =
      std::min({ sw ? 20.f : 18.f, rect.height - 2 * inset, (rect.width - 2 * inset) / aspect });
  Rectf mark{ rect.x + inset, Center(rect).y - side * .5f, side * aspect, side };
  const float radius = radio || sw ? side * .5f : std::min(5.f, p.radius);
  const float border = std::max(1.f, p.borderWidth);
  const Color fill = item.disabled  ? p.disabled
                     : value        ? p.accent
                     : item.held    ? p.pressed
                     : item.hovered ? p.hovered
                                    : p.normal;
  if (item.focus > 0 && !item.disabled) {
    Box(Inset(mark, -inset, -inset), Alpha(p.focused, item.focus), radius + inset);
    Box(Inset(mark, -inset / 3, -inset / 3), p.surface, radius + inset / 3);
  }
  const auto edge = value && !item.disabled ? p.accent : Lerp(p.border, p.text, .24f);
  FrameBox(mark, fill, edge, radius, border);
  const auto ink = item.disabled ? p.disabledText : p.accentText;
  if (sw) {
    const auto inset = std::min(2.f, side * .25f);
    Oval(Inset({ mark.x + (value ? mark.width - side : 0), mark.y, side, side }, inset, inset),
         item.disabled ? p.disabledText
         : value       ? p.accentText
                       : p.secondary);
  } else if (value && radio) {
    Oval(Inset(mark, .27f * side, .27f * side), ink);
  } else if (value) {
    Point2f joint{ mark.x + .42f * side, mark.y + .72f * side };
    Line({ mark.x + .22f * side, mark.y + .5f * side }, joint, .12f * side, ink);
    Line(joint, { mark.x + .78f * side, mark.y + .27f * side }, .12f * side, ink);
  }
  auto content = rect;
  content.x += inset + mark.width + p.gap;
  content.width -= inset + mark.width + p.gap;
  Text(label, content, p, Ink(item));
  return item.activated;
}
} // namespace detail

void GUIContext::Label(std::string_view text, GUIOptions options) {
  auto p = detail::Override(Style(), options.style);
  const auto area = Available();
  const float width = std::max(0.f, area.width - 2 * p.margin.x);
  float height = detail::LineHeight(p);
  if (!options.bounds && !options.height && !state->Current().columns && width > 0) {
    height = std::max(height, state->Layout(text, p, width)->Size().y);
  }
  auto rect = state->Next(options, p, height);
  state->Decorate(GUIRole::Label, text, rect);
  state->Text(text, rect, p, options.disabled ? p.disabledText : p.text, GUIAlign::Start, true);
}
void GUIContext::Image(GUIId texture, std::string_view description, GUIOptions options) {
  detail::Require(texture != 0, "Missing GUI image key");
  const auto p = detail::Override(Style(), options.style);
  const auto rect = state->Next(options, p, 64);
  state->Decorate(GUIRole::Image, description, rect);
  state->Add({ .kind = GUIDrawKind::Image,
               .bounds = rect,
               .clip = rect,
               .color = detail::Alpha(Color::White, options.disabled ? .5f : 1.f),
               .image = texture });
}
bool GUIContext::Checkbox(std::string_view label, bool &value, GUIOptions options) {
  return state->Toggle(label, value, GUIRole::Checkbox, options);
}
bool GUIContext::Radio(std::string_view label, int &value, int choice, GUIOptions options) {
  bool checked = value == choice;
  if (state->Toggle(label, checked, GUIRole::Radio, options) && value != choice) {
    value = choice;
    return true;
  }
  return false;
}
bool GUIContext::Switch(std::string_view label, bool &value, GUIOptions options) {
  return state->Toggle(label, value, GUIRole::Switch, options);
}
bool GUIContext::Slider(std::string_view label, float &value, float minimum, float maximum,
                        GUIOptions options) {
  CheckRange(value, minimum, maximum);
  auto item = state->Interact(label, GUIRole::Slider, options, Adjust);
  const auto &p = item.style;
  auto bounds = item.rect;
  const float inset = std::min({ 2.f, bounds.height * .1f, bounds.width * .1f });
  const float thumb = std::min({ 16.f, bounds.height * .4f, bounds.width - 2 * inset });
  const float width = bounds.width - thumb - 2 * inset;
  const float start = bounds.x + inset + thumb * .5f;
  const float y = bounds.y + bounds.height - thumb * .5f - inset;
  const float before = value;
  if (!item.disabled) {
    if ((item.pressed || item.held || item.released) && width > 0) {
      value = std::lerp(minimum, maximum, std::clamp((item.point.x - start) / width, 0.f, 1.f));
    }
    if (item.steps) {
      value = std::clamp(value + (maximum - minimum) * .01f * item.steps, minimum, maximum);
    }
  }
  const float position = width * std::clamp((value - minimum) / (maximum - minimum), 0.f, 1.f);
  const auto number = Number(value);
  state->Describe(item, number);
  const auto accent = item.disabled ? p.disabledText : p.accent;
  const auto half = std::min(2.f, thumb * .5f);
  state->Box({ start, y - half, width, 2 * half }, p.border, half);
  state->Box({ start, y - half, position, 2 * half }, accent, half);
  Rectf knob{ start + position - thumb * .5f, y - thumb * .5f, thumb, thumb };
  if (item.focus > 0 && !item.disabled) {
    state->Oval(detail::Inset(knob, -inset, -inset), detail::Alpha(p.focused, item.focus));
  }
  state->Oval(knob, item.disabled ? p.border : p.accent);
  const float stroke = item.held ? 4 : 2;
  state->Oval(detail::Inset(knob, stroke, stroke), item.disabled ? p.disabled : p.surface);
  bounds.height -= thumb + 2 * inset;
  float reserve = std::min(bounds.width * .5f, state->Layout(number, p)->Size().x + 2);
  state->Text(number, { bounds.x + bounds.width - reserve, bounds.y, reserve, bounds.height }, p, Ink(item),
              GUIAlign::End);
  bounds.width -= reserve + p.gap;
  state->Text(label, bounds, p, Ink(item));
  return value != before;
}
bool GUIContext::DragNumber(std::string_view label, float &value, float minimum, float maximum, float step,
                            GUIOptions options) {
  CheckRange(value, minimum, maximum);
  detail::Require(step > 0 && std::isfinite(step), "Invalid GUI drag step");
  auto item = state->Interact(label, GUIRole::SpinButton, options, Adjust);
  const float before = value;
  const float delta = item.steps + ((item.held || item.released) ? item.delta.x : 0);
  if (delta) {
    value = std::clamp(value + step * delta, minimum, maximum);
  }
  state->Describe(item, Number(value));
  state->Paint(item);
  state->Text(std::string(label) + "   " + Number(value), detail::Caption(item), item.style, Ink(item),
              GUIAlign::Center);
  return before != value;
}
void GUIContext::Progress(std::string_view label, float fraction, GUIOptions options) {
  detail::Require(std::isfinite(fraction), "Nonfinite progress");
  const auto p = detail::Override(Style(), options.style);
  auto rect = state->Next(options, p, label.empty() ? 6.f : detail::LineHeight(p) + 12);
  fraction = std::clamp(fraction, 0.f, 1.f);
  state->Decorate(GUIRole::Progress, label, rect, Number(100 * fraction) + "%");
  const float h = std::min(rect.height, 6.f);
  state->Text(label, { rect.x, rect.y, rect.width, rect.height - h - 4 }, p,
              options.disabled ? p.disabledText : p.text);
  Rectf bar{ rect.x, rect.y + rect.height - h, rect.width, h };
  state->Box(bar, p.border, h * .5f);
  bar.width *= fraction;
  state->Box(bar, options.disabled ? p.disabledText : p.accent, h * .5f);
}
void GUIContext::Separator(GUIOptions options) {
  const auto p = detail::Override(Style(), options.style);
  auto rect = state->Next(options, p, std::max(p.borderWidth, 1.f));
  state->Decorate(GUIRole::Separator, {}, rect);
  state->Box(rect, p.border);
}
void GUIContext::Tooltip(std::string_view text) {
  auto &s = *state;
  s.Check();
  if (!s.lastHot || text.empty() || s.Current().popup != s.Top()) {
    return;
  }
  const auto &p = s.styles.back();
  const float width = std::min({ 320.f, s.root.width, s.Layout(text, p)->Size().x + 2 * p.padding.x });
  const float height = s.Layout(text, p, std::max(0.f, width - 2 * p.padding.x))->Size().y + 2 * p.padding.y;
  const auto rect =
      detail::Fit({ s.lastBounds.x, s.lastBounds.y + s.lastBounds.height + 5, width, height }, s.root);
  s.Push(Id("tooltip"), rect, {}, detail::PreviewLayer, true);
  s.Surface(rect, p);
  s.Text(text, detail::Inset(rect, p.padding.x, 0), p, p.text, GUIAlign::Start, true);
  s.Pop(false);
}
} // namespace dune
