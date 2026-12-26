#include "State.hpp"

namespace dune {
namespace detail {
void ButtonOptions(GUIOptions &options) {
  Require(options.variant >= GUIButtonStyle::Default && options.variant <= GUIButtonStyle::Link &&
              options.size >= GUIButtonSize::Small && options.size <= GUIButtonSize::Large,
          "Invalid GUI button style or size");
  if (options.primary && options.variant == GUIButtonStyle::Default) {
    options.variant = GUIButtonStyle::Primary;
  }
  if (!options.style.padding && options.size != GUIButtonSize::Medium) {
    options.style.padding = options.size == GUIButtonSize::Small ? Size2f{ 8, 4 } : Size2f{ 16, 10 };
  }
}

Color GUIState::ButtonFace(const Item &item, GUIButtonStyle variant, bool selected, Rectf group,
                           bool afterSelection) {
  const auto &p = item.style;
  const bool flat = variant == GUIButtonStyle::Ghost || variant == GUIButtonStyle::Link;
  const bool danger = variant == GUIButtonStyle::Danger;
  const bool solid = (danger || variant == GUIButtonStyle::Primary) && !selected && !item.disabled;
  const float focus = item.disabled ? 0.f : item.focus;
  Color ink = p.text;
  Color fill = item.held ? p.pressed : Lerp(p.normal, p.hovered, item.hover);
  Color border = p.border;
  if (item.disabled) {
    ink = p.disabledText;
    fill = selected ? Lerp(p.disabled, p.selected, .6f) : p.disabled;
    border = p.highContrast ? p.border : Lerp(p.border, fill, .35f);
  } else if (selected) {
    fill = Lerp(p.selected, p.accent, item.held ? .14f : .07f * item.hover);
    border = p.focused;
  } else if (solid) {
    fill = Lerp(danger ? p.danger : p.accent, p.text, item.held ? .16f : .08f * item.hover);
    border = p.highContrast ? p.border : fill;
    ink = danger ? Legible(Color::White, fill) : p.accentText;
  } else if (variant != GUIButtonStyle::Default) {
    fill = item.held ? p.pressed : Lerp(p.surface, p.hovered, item.hover);
    border = flat ? fill : p.focused;
    if (variant != GUIButtonStyle::Ghost) {
      ink = Legible(p.focused, fill);
    }
  }

  const bool visible = !flat || selected || focus > 0 || (!item.disabled && (item.held || item.hover > 0));
  if (group.Empty()) {
    if (visible) {
      Control(item, fill, border);
    }
  } else {
    // Clip a common rounded perimeter to each cell. Only the outside corners are rounded.
    const Rectf cell = PixelRect(item.rect, input.scale);
    if (visible) {
      FrameBox(group, fill, border, p.radius, p.borderWidth, cell);
    }
    const float stroke = PixelStroke(p.borderWidth, input.scale);
    if (item.rect.x > group.x && stroke > 0) {
      const bool outlined =
          !item.disabled && (selected || afterSelection || variant == GUIButtonStyle::Outline);
      const auto rule = outlined ? p.focused : solid ? Lerp(fill, ink, .4f) : p.border;
      const float pad = outlined ? 0.f : flat ? cell.height * .25f : stroke;
      Box({ cell.x, cell.y + pad, std::min(stroke, cell.width), cell.height - 2 * pad }, rule);
    }
  }
  if (focus > 0 && (solid || !group.Empty())) {
    // Solid buttons need contrast against the accent. Joined cells need all four focus edges.
    const auto inset = PixelStroke(p.highContrast ? 2 : 1, input.scale);
    const auto rect = Inset(PixelRect(item.rect, input.scale), inset, inset);
    const auto ring = solid ? ink : p.focused;
    FrameBox(rect, fill, Lerp(fill, ring, focus), std::max(0.f, p.radius - inset), group.Empty() ? 1 : 2);
  }
  return ink;
}

void GUIState::ButtonCaption(const Item &item, std::string_view label, Color ink, GUIButtonStyle variant) {
  Text(label, Caption(item), item.style, ink, GUIAlign::Center, false, variant == GUIButtonStyle::Link);
}
} // namespace detail

namespace {
bool TextButton(detail::GUIState &s, std::string_view label, GUIOptions &options, bool *toggle) {
  detail::ButtonOptions(options);
  auto item = s.Interact(label, GUIRole::Button, options);
  if (toggle && item.activated) {
    *toggle = !*toggle;
  }
  const bool selected = toggle ? *toggle : options.selected;
  s.Describe(item, toggle ? (selected ? "On" : "Off") : "", selected);
  const auto ink = s.ButtonFace(item, options.variant, selected);
  s.ButtonCaption(item, label, ink, options.variant);
  return item.activated;
}

void ButtonImage(detail::GUIState &s, const detail::Item &item, GUIId texture, Rectf rect) {
  if (!rect.Empty()) {
    s.Add({ .kind = GUIDrawKind::Image,
            .bounds = rect,
            .clip = item.clip,
            .color = detail::Alpha(Color::White, item.disabled ? .4f : 1.f),
            .image = texture });
  }
}

std::optional<std::size_t> Buttons(GUIContext &ui, detail::GUIState &s, std::string_view key,
                                   std::span<const std::string_view> labels, GUIOptions &options,
                                   std::size_t *selected) {
  detail::Require(!labels.empty() && labels.size() <= 4096 && (!selected || *selected < labels.size()),
                  "Invalid GUI button group or selection");
  std::size_t remaining = detail::TextLimit;
  for (const auto label : labels) {
    detail::Require(label.size() <= remaining, "GUI button group labels exceed 1 MiB");
    remaining -= label.size();
  }
  detail::ButtonOptions(options);
  const auto p = detail::Override(ui.Style(), options.style);
  const auto area = s.Next(options, p, detail::ControlHeight(p));
  const auto id = ui.Id(key);
  ui.BeginGroup(key, area);
  const auto first = s.elements.size();
  const auto firstHit = s.hits.size();
  std::optional<std::size_t> action;
  const auto role = selected ? GUIRole::Radio : GUIRole::Button;
  const auto actions = Flags{ GUIAction::Focus } | GUIAction::Activate;
  for (std::size_t i = 0; i < labels.size(); ++i) {
    ui.PushId(i);
    const auto item = s.Interact(labels[i], role,
                                 { .key = "button",
                                   .bounds = detail::TabBounds(area, i, labels.size()),
                                   .disabled = options.disabled },
                                 actions, 0, id);
    ui.PopId();
    // Keys in a single batch are routed to the original cell. Confirm the cell focused
    // at the time of Enter or Space, even if another arrow follows it.
    auto cursor = i;
    for (const auto *event : item.events) {
      if (auto next = event->Step(cursor, labels.size())) {
        cursor = *next;
        if (selected) {
          *selected = cursor;
        }
      } else if (event->action == GUIAction::Activate) {
        const auto target = event->kind == detail::Kind::Key ? cursor : i;
        if (selected) {
          *selected = target;
        } else if (!action) {
          action = target;
        }
      }
    }
    if (item.focused && cursor != i) {
      ui.Focus(detail::Hash(detail::Hash(id, cursor), "button"));
    }
  }
  // An arrow key may have moved focus to a preceding cell. Paint the resolved selection only once.
  detail::Item cell{ .style = p, .disabled = options.disabled };
  bool hot = false;
  for (std::size_t i = 0; i < labels.size(); ++i) {
    auto &element = s.elements[first + i];
    element.selected = selected && *selected == i;
    // A segmented control is one tab stop. Independent actions remain individually reachable.
    s.hits[firstHit + i].skipTab = selected && !element.selected;
    cell.rect = detail::TabBounds(area, i, labels.size());
    cell.held = element.pressed;
    cell.hover = s.Animate(detail::Hash(element.id, "hover"), element.hovered, s.theme.hover);
    cell.focus = s.Animate(detail::Hash(element.id, "focus"), element.id == s.focus, s.theme.focus);
    hot |= element.hovered || element.id == s.focus;
    const auto ink =
        s.ButtonFace(cell, options.variant, element.selected, area, selected && *selected + 1 == i);
    s.ButtonCaption(cell, element.name, ink, options.variant);
  }
  ui.EndGroup();
  s.lastBounds = area;
  s.lastHot = hot;
  return action;
}
} // namespace

bool GUIContext::Button(std::string_view label, GUIOptions options) {
  return TextButton(*state, label, options, nullptr);
}
bool GUIContext::ToggleButton(std::string_view label, bool &value, GUIOptions options) {
  return TextButton(*state, label, options, &value);
}
bool GUIContext::ImageButton(std::string_view label, GUIId texture, GUIOptions options) {
  detail::Require(texture != 0, "Missing GUI image key");
  detail::ButtonOptions(options);
  auto item = state->Interact(label, GUIRole::Button, options);
  state->Describe(item, {}, options.selected);
  state->ButtonFace(item, options.variant, options.selected);
  ButtonImage(*state, item, texture, detail::Inset(item.rect, item.style.padding.x, item.style.padding.y));
  return item.activated;
}
bool GUIContext::IconButton(std::string_view label, GUIId texture, GUIOptions options) {
  detail::Require(texture && !label.empty(), "An icon button needs an image key and accessible name");
  detail::ButtonOptions(options);
  auto &s = *state;
  if (!options.showLabel && !options.bounds && !s.Current().columns) {
    const auto p = detail::Override(Style(), options.style);
    auto slot = s.Next(options, p, detail::ControlHeight(p));
    slot.width = std::min(slot.width, slot.height);
    options.bounds = slot;
  }
  const auto item = s.Interact(label, GUIRole::Button, options);
  s.Describe(item, {}, options.selected);
  const auto ink = s.ButtonFace(item, options.variant, options.selected);
  const auto &p = item.style;
  const auto r = item.rect;
  const float factor = options.size == GUIButtonSize::Small   ? .8f
                       : options.size == GUIButtonSize::Large ? 1.2f
                                                              : 1.f;
  const float side =
      std::min({ std::round(detail::LineHeight(p) * factor), r.width * .75f, r.height * .75f });
  Rectf icon{ r.x + (r.width - side) * .5f, r.y + (r.height - side) * .5f, side, side };
  if (options.showLabel) {
    auto content = detail::Caption(item);
    const float natural = s.Layout(label, p)->Size().x;
    const float width = std::min(natural, content.width - side - p.gap);
    if (width > 0 && (width == natural || width >= s.Layout("…", p)->Size().x)) {
      icon.x = content.x + (content.width - width - side - p.gap) * .5f;
      content.x = icon.x + side + p.gap;
      content.width = width;
      s.Text(label, content, p, ink, GUIAlign::Start, false, options.variant == GUIButtonStyle::Link);
    }
  }
  ButtonImage(s, item, texture, icon);
  return item.activated;
}
bool GUIContext::SegmentedControl(std::string_view key, std::span<const std::string_view> labels,
                                  std::size_t &selected, GUIOptions options) {
  const auto before = selected;
  Buttons(*this, *state, key, labels, options, &selected);
  state->redraw |= selected != before;
  return selected != before;
}
std::optional<std::size_t>
GUIContext::ButtonGroup(std::string_view key, std::span<const std::string_view> labels, GUIOptions options) {
  return Buttons(*this, *state, key, labels, options, nullptr);
}
} // namespace dune
