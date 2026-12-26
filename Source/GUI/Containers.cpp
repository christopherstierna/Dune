#include "State.hpp"

namespace dune {
namespace {
constexpr auto Adjust = Flags{ GUIAction::Focus } | GUIAction::Increment | GUIAction::Decrement;
void Grip(detail::GUIState &s, Rectf rect, GUIAxis axis, const detail::Item &item) {
  auto center = detail::Center(rect);
  const auto &p = item.style;
  const bool active = item.held || item.focused || item.hovered;
  const auto ink = item.held || item.focused ? p.focused : item.hovered ? p.secondary : p.border;
  const bool vertical = axis == GUIAxis::Horizontal;
  const float length = vertical ? rect.height : rect.width;
  const float extent = active || p.highContrast ? length : std::min(32.f, length);
  const float width = std::min(3.f, vertical ? rect.width : rect.height);
  const float w = vertical ? width : extent, h = vertical ? extent : width;
  s.Box(detail::PixelRect({ center.x - w * .5f, center.y - h * .5f, w, h }, s.input.scale), ink, 1.5f);
}
} // namespace

Rectf detail::GUIState::Scroll(GUIId id, Rectf bounds, float height, float &offset) {
  Require(Valid(bounds) && std::isfinite(height) && height >= 0 && std::isfinite(offset),
          "Invalid GUI scroll range");
  const auto &group = Current();
  const auto visible = Clip(group.clip, bounds);
  const float limit = std::max(0.f, height - bounds.height);
  offset = std::clamp(offset, 0.f, limit);
  if (!limit || visible.Empty()) {
    return bounds;
  }
  hits.push_back({ id, visible, group.popup, group.layer, GUIRole::Scroll });
  if (group.popup == Top()) {
    for (auto &event : events) {
      if (event.kind == Kind::Wheel && !event.claimed && (!event.target || event.target == id) &&
          visible.Contains(event.point)) {
        offset = std::clamp(offset - event.delta.y, 0.f, limit);
        Consume(event);
      }
    }
    if (dragActive && !dragReleased && visible.Contains(pointer) && group.layer >= pointerLayer) {
      const float edge = std::min(24.f, visible.height * .25f);
      const float delta = pointer.y - visible.y < edge                    ? -8
                          : pointer.y - visible.y > visible.height - edge ? 8
                                                                          : 0;
      const float next = std::clamp(offset + delta, 0.f, limit);
      redraw |= offset != next;
      offset = next;
    }
  }
  const float w = std::min(10.f, bounds.width);
  bounds.width -= w;
  Rectf track{ bounds.x + bounds.width, bounds.y, w, bounds.height };
  const float extent =
      std::clamp(bounds.height * bounds.height / height, std::min(16.f, bounds.height), bounds.height);
  auto bar = Interact("Scroll", GUIRole::Slider, { .key = "scroll-bar", .bounds = track }, Adjust);
  if ((bar.held || bar.released) && track.height > extent) {
    offset = limit * std::clamp((bar.point.y - track.y - extent * .5f) / (track.height - extent), 0.f, 1.f);
  }
  offset = std::clamp(offset - 24 * bar.steps, 0.f, limit);
  Describe(bar, std::to_string(static_cast<int>(100 * (offset / limit))) + "%");
  track.y += (track.height - extent) * (offset / limit);
  track.height = extent;
  Box(Inset(track, 2, 1), bar.hovered || bar.held || bar.focused ? bar.style.secondary : bar.style.border, 4);
  return bounds;
}

void GUIContext::BeginScroll(std::string_view key, Rectf bounds, float contentHeight, float &offset) {
  auto &s = *state;
  auto id = Id(key);
  s.Push(id, bounds);
  s.Decorate(GUIRole::Scroll, key, bounds);
  auto body = s.Scroll(id, bounds, contentHeight, offset);
  auto &g = s.groups.back();
  g.clip = detail::Clip(g.clip, body);
  g.area = { body.x, body.y - offset, body.width, std::max(body.height, contentHeight) };
  g.y = g.area.y;
}

GUISplit GUIContext::Split(std::string_view key, Rectf bounds, GUIAxis axis, float &ratio) {
  detail::Require(detail::Valid(bounds) && std::isfinite(ratio) &&
                      (axis == GUIAxis::Horizontal || axis == GUIAxis::Vertical),
                  "Invalid GUI split");
  ratio = std::clamp(ratio, .05f, .95f);
  const bool row = axis == GUIAxis::Horizontal;
  const float full = row ? bounds.width : bounds.height;
  const float gap = std::min(8.f, full);
  const float available = full - gap;
  auto divider = [&] {
    return row ? Rectf{ bounds.x + available * ratio, bounds.y, gap, bounds.height }
               : Rectf{ bounds.x, bounds.y + available * ratio, bounds.width, gap };
  };
  auto item = state->Interact(key, GUIRole::Splitter, { .bounds = divider() }, Adjust);
  if (available > 0) {
    if (item.held || item.released) {
      const float value = (row ? item.point.x - bounds.x : item.point.y - bounds.y) - gap * .5f;
      ratio = std::clamp(value / available, .05f, .95f);
    }
    ratio = std::clamp(ratio + item.steps * .025f, .05f, .95f);
  }
  const auto r = divider();
  state->hits[item.hit].rect = state->elements[item.element].bounds = detail::Clip(state->Current().clip, r);
  state->Describe(item, std::to_string(static_cast<int>(ratio * 100)) + "%");
  Grip(*state, r, axis, item);
  auto a = bounds, b = bounds;
  if (row) {
    a.width = ratio * available;
    b.x = r.x + gap;
    b.width = available - a.width;
  } else {
    a.height = ratio * available;
    b.y = r.y + gap;
    b.height = available - a.height;
  }
  return { a, b };
}

void GUIContext::BeginFloating(std::string_view title, Rectf &bounds, GUIOptions options) {
  auto &s = *state;
  detail::Require(detail::Valid(bounds) && !bounds.Empty(), "Invalid floating bounds");
  bounds = detail::Fit(bounds, s.root);
  auto id = Id(options.key.empty() ? title : options.key);
  const auto layer = std::min(s.floatingLayer++, detail::PopupLayer - 1);
  s.Push(id, s.root, {}, std::max(layer, s.Current().layer), true);
  const auto background = s.hits.size();
  s.Block(bounds);
  const auto bar = detail::TabHeight(detail::Override(Style(), options.style));
  auto titleBar = [&] { return Rectf{ bounds.x, bounds.y, bounds.width, std::min(bounds.height, bar) }; };
  auto grip = [&] { return AnchorGUI(bounds, { 14, 14 }, GUIAlign::End, GUIAlign::End); };
  auto header = s.Interact(
      title, GUIRole::Group,
      { .key = "title", .bounds = titleBar(), .disabled = options.disabled, .style = options.style }, Adjust);
  auto size =
      s.Interact("Resize", GUIRole::Splitter, { .bounds = grip(), .disabled = options.disabled }, Adjust);
  if (header.held || header.released) {
    bounds.x += header.delta.x;
    bounds.y += header.delta.y;
  }
  if (header.steps) {
    bounds.x += header.steps * 8;
  }
  if (size.held || size.released || size.steps) {
    bounds.width = std::max(96.f, bounds.width + size.delta.x + 8 * size.steps);
    bounds.height = std::max(70.f, bounds.height + size.delta.y + 8 * size.steps);
  }
  bounds = detail::Fit(bounds, s.root);
  s.hits[background].rect = bounds;
  s.hits[header.hit].rect = s.elements[header.element].bounds = titleBar();
  s.hits[size.hit].rect = s.elements[size.element].bounds = grip();
  const auto &p = header.style;
  s.Surface(bounds, p);
  const auto padding = detail::PanelPadding(p);
  s.Text(title, detail::Inset(titleBar(), padding.x, 0), p, p.text);
  auto bottom = Point2f{ bounds.x + bounds.width, bounds.y + bounds.height };
  s.Line(bottom - Vector2f{ 11, 4 }, bottom - Vector2f{ 4, 11 }, 2, size.focused ? p.focused : p.secondary);
  auto &g = s.groups.back();
  g.area = detail::Inset({ bounds.x, bounds.y + bar, bounds.width, std::max(0.f, bounds.height - bar) },
                         padding.x, padding.y);
  g.y = g.area.y;
  g.clip = detail::Clip(g.clip, g.area);
}

bool GUIContext::Disclosure(std::string_view label, bool &expanded, GUIOptions options) {
  auto item = state->Interact(label, GUIRole::Button, options);
  if (item.activated) {
    expanded = !expanded;
  }
  auto &s = *state;
  s.Describe(item, {}, false, expanded);
  auto &p = item.style;
  const float t = s.Animate(detail::Hash(item.id, "disclosure"), expanded, s.theme.disclosure);
  auto r = item.rect;
  if (item.focused || item.hovered) {
    s.Paint(item);
  }
  Point2f origin{ r.x + 10, detail::Center(r).y };
  auto turn = Transform2D::Rotation(t * 1.57079633f);
  const Color ink = item.disabled ? p.disabledText : p.text;
  const auto joint = origin + turn.TransformVector({ 2, 0 });
  s.Line(origin + turn.TransformVector({ -2, -4 }), joint, 1.8f, ink);
  s.Line(joint, origin + turn.TransformVector({ -2, 4 }), 1.8f, ink);
  r.x += 22;
  r.width -= 22;
  s.Text(label, r, p, ink);
  return expanded;
}

void detail::GUIState::TabStrip(Rectf bounds, const GUIPalette &p, std::size_t first, std::size_t selected,
                                TabStyle style) {
  // Resolve the whole strip before painting. Keyboard navigation can select an earlier sibling.
  const bool dock = style == TabStyle::Dock;
  const auto count = elements.size() - first;
  const bool title = dock && count == 1;
  if (dock) {
    const auto t = std::min(p.borderWidth, bounds.height);
    Box(PixelRect({ bounds.x, bounds.y + bounds.height - t, bounds.width, t }, input.scale), p.border);
  } else {
    Box(PixelRect(bounds, input.scale), p.normal, p.radius);
  }
  for (std::size_t i = 0; i < count; ++i) {
    auto &element = elements[first + i];
    const bool active = i == selected;
    element.selected = active;
    const auto rect = TabBounds(bounds, i, count);
    const auto gap = std::min({ 3.f, rect.width * .1f, rect.height * .1f });
    const auto pill = Inset(rect, gap, gap);
    const float hover = Animate(Hash(element.id, "hover"), element.hovered, theme.hover);
    const float focusAmount = Animate(Hash(element.id, "focus"), element.id == focus, theme.focus);
    Color fill = dock ? p.surface : p.normal;
    Color ink = p.secondary;
    if (active && !title) {
      fill = p.selected;
      ink = p.text;
    } else {
      fill = Lerp(fill, p.hovered, hover);
      if (title || element.hovered) {
        ink = p.text;
      }
    }
    if (element.pressed) {
      fill = active ? Lerp(fill, p.accent, .1f) : p.pressed;
    }
    // A popup blocks input behind it but should leave the active page visible.
    if (style == TabStyle::Disabled) {
      fill = p.disabled;
      ink = p.disabledText;
    }
    const bool outlined = active && !title && p.highContrast;
    const auto edge = outlined ? p.focused : fill;
    const float thickness = std::max(outlined ? p.borderWidth : 0.f, focusAmount * (p.highContrast ? 3 : 2));
    if ((active && !title) || element.pressed || hover > 0 || thickness > 0) {
      FrameBox(pill, fill, Lerp(edge, p.focused, focusAmount), std::max(0.f, p.radius - 1), thickness);
    }
    const float padding = title ? PanelPadding(p).x : gap + 3;
    Text(element.name, Inset(rect, padding, 0), p, ink, title ? GUIAlign::Start : GUIAlign::Center);
  }
}

bool GUIContext::Tabs(std::string_view key, std::span<const std::string_view> labels, std::size_t &selected,
                      GUIOptions options) {
  detail::Require(!labels.empty() && labels.size() <= 4096 && selected < labels.size(),
                  "Invalid GUI tab selection");
  const auto initial = selected;
  auto p = detail::Override(Style(), options.style);
  auto area = state->Next(options, p, detail::TabHeight(p));
  BeginGroup(key, area);
  const auto first = state->elements.size();
  for (std::size_t i = 0; i < labels.size(); ++i) {
    PushId(i);
    auto item = state->Interact(labels[i], GUIRole::Tab,
                                { .key = "tab",
                                  .bounds = detail::TabBounds(area, i, labels.size()),
                                  .disabled = options.disabled,
                                  .style = options.style });
    if (item.activated) {
      selected = i;
    }
    if (auto destination = item.TabDestination(i, labels.size())) {
      selected = *destination;
      Focus(detail::Hash(detail::Hash(state->scopes[state->scopes.size() - 2], selected), "tab"));
    }
    PopId();
  }
  state->TabStrip(area, p, first, selected,
                  options.disabled ? detail::TabStyle::Disabled : detail::TabStyle::Standard);
  EndGroup();
  state->redraw |= initial != selected;
  return selected != initial;
}

void GUIContext::OpenPopup(std::string_view key, bool modal) {
  auto &s = *state;
  auto id = Id(key);
  if (s.Current().popup != s.Top() || std::ranges::find(s.popups, id, &detail::Popup::id) != s.popups.end()) {
    return;
  }
  detail::Require(s.popups.size() < 32, "Too many GUI popups");
  s.popups.push_back({ id, s.focus, {}, modal });
  s.lastHot = false;
  s.pendingCanvas = s.pendingPin = 0;
  for (auto &element : s.elements) {
    element.disabled = true;
    element.actions = {};
  }
  s.SetFocus(0);
  s.CancelPointer();
  s.redraw = true;
}
bool GUIContext::BeginPopup(std::string_view key, Rectf bounds) {
  auto &s = *state;
  const auto id = Id(key);
  auto found = std::ranges::find(s.popups, id, &detail::Popup::id);
  if (found == s.popups.end()) {
    return false;
  }
  detail::Require(detail::Valid(bounds) && !bounds.Empty() && !found->submitted, "Invalid GUI popup");
  bounds = detail::Fit(bounds, s.root);
  found->bounds = bounds;
  found->submitted = true;
  const auto &p = s.styles.back();
  s.Push(id, s.root, {}, detail::PopupLayer + static_cast<unsigned>(found - s.popups.begin()), true);
  auto &g = s.groups.back();
  g.popup = id;
  g.popupScope = true;
  const float t = s.Animate(detail::Hash(id, "popup"), true, s.theme.popup);
  g.opacity *= .55f + t * .45f;
  if (found->modal) {
    s.Box(s.root, { 12, 16, 24, 95 });
  }
  s.Surface(bounds, p);
  const auto role = found->modal ? GUIRole::Dialog : GUIRole::Group;
  detail::Require(s.seen.insert(id).second, "Duplicate GUI popup ID");
  s.hits.push_back({ id, bounds, id, g.layer, role, GUIAction::Dismiss });
  s.Decorate(role, key, bounds);
  s.elements.back().id = id;
  if (id == s.Top()) {
    s.elements.back().actions = GUIAction::Dismiss;
  }
  const auto padding = found->modal ? detail::PanelPadding(p) : p.padding;
  g.area = detail::Inset(bounds, padding.x, padding.y);
  g.clip = bounds;
  g.y = g.area.y;
  return true;
}
void GUIContext::ClosePopup() {
  state->Check();
  state->Dismiss();
}
void GUIContext::EndPopup() {
  state->Pop(true);
}

void GUIContext::DragSource(const GUIDrag &payload) {
  auto &s = *state;
  s.Check();
  // A split button submits its popup trigger after the main drag target.
  auto source =
      std::find_if(s.hits.rbegin(), s.hits.rend(), [&](const auto &hit) { return hit.id == s.lastId; });
  detail::Require(s.lastId && source != s.hits.rend() && payload.type && payload.item &&
                      payload.preview.size() <= 1024 && detail::ValidUtf8(payload.preview, false),
                  "Invalid GUI drag source");
  auto &hit = *source;
  if (!hit.actions || hit.rect.Empty() || hit.popup != s.Top()) {
    return;
  }
  hit.draggable = true;
  if (s.capture == s.lastId || (s.dragReleased && s.dragSource == s.lastId)) {
    s.dragSubmitted = true;
    if (s.dragSource != s.lastId || !s.drag.type) {
      s.dragSource = s.lastId;
      s.drag = payload;
    } else if (s.drag.item != payload.item || s.drag.type != payload.type) {
      s.CancelPointer();
      return;
    }
    if (s.capture == s.lastId) {
      s.dragCandidate = s.lastId;
    }
  }
}
void GUIContext::DropTarget(std::string_view key, Rectf bounds, GUIId type, bool accept) {
  auto &s = *state;
  const auto &g = s.Current();
  detail::Require(detail::Valid(bounds) && type, "Invalid GUI drop target");
  auto rect = detail::Clip(g.clip, bounds);
  if (!s.dragActive || !rect.Contains(s.dragReleased ? s.dropPoint : s.pointer) || g.popup != s.Top()) {
    return;
  }
  const auto depth = s.groups.size();
  if (s.target && (s.target->layer > g.layer || (s.target->layer == g.layer && s.target->depth > depth))) {
    return;
  }
  s.target = detail::DropZone{ Id(key), type, rect, depth, g.layer, accept };
}

std::optional<GUIDrop> detail::GUIState::FinishDrag() {
  if (!dragSubmitted) {
    if (dragSource && dragSource == capture) {
      CancelPointer();
    }
    dragSource = 0;
    dragActive = false;
    return {};
  }
  if (!dragActive) {
    if (!capture) {
      dragSource = 0;
      drag = {};
    }
    return {};
  }
  const bool ok = target && target->accepts && target->type == drag.type && target->id != dragSource &&
                  std::ranges::none_of(hits, [&](const Hit &hit) {
                    return hit.layer > target->layer && hit.rect.Contains(dragReleased ? dropPoint : pointer);
                  });
  if (dragReleased) {
    const auto source = dragSource;
    dragSource = 0;
    dragActive = false;
    const auto payload = std::exchange(drag, {});
    if (ok) {
      return GUIDrop{ source, target->id, payload, dropPoint, dropPoint.y >= Center(target->rect).y };
    }
    return {};
  }
  const auto &p = styles.back();
  Push(Id("drag-preview"), root, {}, PreviewLayer, true);
  const auto color = ok ? p.focused : p.danger;
  if (target) {
    Box(target->rect, Alpha(color, .14f), 4);
    Border(target->rect, color, 2);
    if (ok) {
      auto r = target->rect;
      if (pointer.y >= Center(r).y) {
        r.y += r.height - 3;
      }
      r.height = 3;
      Box(r, color);
    }
  }
  auto preview = Fit(
      { pointer.x + 14, pointer.y + 12, std::min(256.f, Layout(drag.preview, p)->Size().x + 32), 30 }, root);
  Surface(preview, p);
  Oval({ preview.x + 7, preview.y + 11, 8, 8 }, color);
  Text(drag.preview, { preview.x + 20, preview.y, preview.width - 24, preview.height }, p, p.text);
  Pop(false);
  return {};
}
} // namespace dune
