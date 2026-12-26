#include "State.hpp"

namespace dune {
namespace {
float RowHeight(const GUIPalette &p) {
  // Dense rows reserve at least four units above and below the text, including the inset highlight.
  return std::max(28.f, detail::LineHeight(p) + 2 * std::max(4.f, p.padding.y - 2));
}
constexpr auto Adjust = Flags{ GUIAction::Focus } | GUIAction::Increment | GUIAction::Decrement;

// Route navigation before computing the visible range. The destination may be many screens away.
// Retarget later keys in the same batch so Down followed by Enter still invokes exactly one row.
template <typename RowId>
std::optional<std::size_t> NavigateRows(detail::GUIState &s, GUIId collection, std::size_t count,
                                        float height, float row, float &offset, RowId id) {
  if (!count || s.Current().popup != s.Top()) {
    return {};
  }
  auto focused = std::ranges::find(s.previous, s.focus, &detail::Hit::id);
  if (focused == s.previous.end() || focused->collection != collection || focused->row >= count ||
      id(focused->row) != focused->id) {
    return {};
  }
  std::optional<std::size_t> result;
  for (auto &event : s.events) {
    if (event.kind != detail::Kind::Key || event.claimed || event.target != focused->id) {
      continue;
    }
    event.target = s.focus;
    auto key = event.key.key;
    if (!event.key.pressed || (key != Key::Up && key != Key::Down && key != Key::Home && key != Key::End)) {
      continue;
    }
    s.Consume(event);
    auto next = result.value_or(focused->row);
    const bool reverse = key == Key::Up || key == Key::End;
    if (key == Key::Home || key == Key::End) {
      next = reverse ? count - 1 : 0;
    } else {
      if ((reverse && !next) || (!reverse && next + 1 == count)) {
        continue;
      }
      next = reverse ? next - 1 : next + 1;
    }
    while (!id(next) && ((reverse && next) || (!reverse && next + 1 < count))) {
      next = reverse ? next - 1 : next + 1;
    }
    if (auto target = id(next)) {
      result = next;
      s.SetFocus(target);
      const auto minimum = std::max(0.f, (next + 1) * row - height);
      offset = std::clamp(offset, minimum, std::max(next * row, minimum));
      s.redraw = true;
    }
  }
  return result;
}

Rectf PopupBounds(Rectf anchor, Size2f size, Rectf root, float minimum) {
  const float top = anchor.y - 4, bottom = anchor.y + anchor.height + 4;
  const float above = top - root.y, below = root.y + root.height - bottom;
  const bool flip = size.y > below && above > below;
  // Scroll a tall popup on the roomier side whenever a full row fits next to its anchor.
  const float space = flip ? above : below;
  if (space >= minimum) {
    size.y = std::min(size.y, space);
  }
  return detail::Fit({ anchor.x, flip ? top - size.y : bottom, size.x, size.y }, root);
}

float MenuInset(const GUIPalette &p) {
  return std::max(p.borderWidth, std::min(4.f, p.padding.y));
}

Rectf MenuBounds(Rectf anchor, std::size_t count, const detail::GUIState &s) {
  const auto &p = s.styles.back();
  const float row = RowHeight(p), padding = 2 * MenuInset(p);
  const auto height = row * std::min<std::size_t>(count, 10) + padding;
  return PopupBounds(anchor, { std::max(176.f, anchor.width), height }, s.root, row + padding);
}

// A later activation can replace an earlier selection. Defer just that one paint and description.
template <typename Draw> struct SingleSelection {
  Draw draw;
  std::optional<detail::Item> pending{};

  void Submit(detail::Item &item, bool selected) {
    if (!selected) {
      draw(item, false);
      return;
    }
    if (pending) {
      draw(*pending, false);
    }
    pending.emplace(std::move(item));
  }
  void Finish() {
    if (pending) {
      draw(*pending, true);
    }
  }
};

// Hit areas meet edge to edge. Inset the painted rows, including their focus rings, within those areas.
void Highlight(detail::GUIState &s, const detail::Item &item, bool selected) {
  if (selected || item.hovered || item.focused || item.held) {
    const auto &p = item.style;
    const auto fill = item.disabled ? p.disabled : item.held ? p.pressed : selected ? p.selected : p.hovered;
    s.Control(item, fill, selected && p.highContrast && !item.disabled ? p.focused : fill);
  }
}

void MenuRow(detail::GUIState &s, detail::Item &item, bool selected, bool command = false) {
  const auto &p = item.style;
  const auto ink = item.disabled ? p.disabledText : p.text;
  const float inset =
      s.elements[item.element].role == GUIRole::ListItem ? std::max(2.f, p.borderWidth + 1) : 0;
  item.rect = detail::Inset(item.rect, inset, std::max(1.f, inset));
  Highlight(s, item, selected);
  auto content = detail::Inset(item.rect, p.padding.x, 0);
  if (command) {
    if (selected && content.width >= 12 && content.height >= 12) {
      const Point2f joint{ content.x + 4, detail::Center(content).y + 3 };
      s.Line(joint - Vector2f{ 3, 3 }, joint, 1.8f, ink);
      s.Line(joint, joint + Vector2f{ 6, -7 }, 1.8f, ink);
    }
    content.x += 16;
    content.width -= 16;
  }
  s.Text(s.elements[item.element].name, content, p, ink);
}

auto ChoiceRows(detail::GUIState &s) {
  return SingleSelection{ [&s](detail::Item &item, bool chosen) {
    s.Describe(item, {}, chosen);
    MenuRow(s, item, chosen);
  } };
}

void Chevron(detail::GUIState &s, Rectf &content, float gap, Color ink, bool ascending = false) {
  if (content.width >= 10 && content.height >= 10) {
    const Point2f point{ content.x + content.width - 5, detail::Center(content).y };
    const float dy = ascending ? -2.f : 2.f;
    s.Line(point - Vector2f{ 4, dy }, point + Vector2f{ 0, dy }, 1.6f, ink);
    s.Line(point + Vector2f{ 0, dy }, point + Vector2f{ 4, -dy }, 1.6f, ink);
    content.width -= 10 + gap;
  }
}

void ChoiceLabel(detail::GUIState &s, const detail::Item &button, std::string_view label,
                 std::string_view value) {
  if (button.clip.Empty()) {
    return;
  }
  const auto &p = button.style;
  const auto ink = button.disabled ? p.disabledText : p.text;
  const auto secondary = button.disabled ? p.disabledText : p.secondary;
  auto content = detail::Inset(button.rect, p.padding.x, 0);
  Chevron(s, content, p.gap, secondary);
  if (value.empty()) {
    s.Text(label, content, p, ink);
    return;
  }
  // Prefer the current value when there is no room for both the title and the value.
  const float title = std::min(content.width * .45f, s.Layout(label, p)->Size().x);
  if (!label.empty() && content.width - title - p.gap >= 2 * p.fontSize) {
    s.Text(label, { content.x, content.y, title, content.height }, p, secondary);
    content.x += title + p.gap;
    content.width -= title + p.gap;
  }
  s.Text(value, content, p, ink, GUIAlign::End);
}

constexpr std::size_t MaxChoices = 100000;

std::optional<std::size_t> ChoicePopup(GUIContext &gui, detail::GUIState &s, const detail::Item &button,
                                       Rectf anchor, std::span<const std::string_view> items,
                                       std::optional<std::size_t> &selected) {
  if (button.activated) {
    gui.OpenPopup("choices");
  }
  std::optional<std::size_t> choice;
  if (!button.disabled && gui.BeginPopup("choices", MenuBounds(anchor, items.size(), s))) {
    auto &popup = s.popups.back();
    const auto &p = s.styles.back();
    const float row = RowHeight(p), inset = MenuInset(p);
    auto bounds = detail::Inset(popup.bounds, inset, inset);
    const auto collection = gui.Id("items");
    auto id = [collection](std::size_t i) { return detail::Hash(detail::Hash(collection, i), "choice"); };
    if (button.activated && selected) {
      popup.offset = std::max(0.f, (*selected + 1) * row - bounds.height);
      s.SetFocus(id(*selected));
    }
    NavigateRows(s, collection, items.size(), bounds.height, row, popup.offset, id);
    auto body = s.Scroll(s.Id("choices-scroll"), bounds, items.size() * row, popup.offset);
    auto visible = VisibleGUIRows(items.size(), row, popup.offset, body.height);
    gui.BeginGroup("items", body);
    auto rows = ChoiceRows(s);
    for (auto i = visible.first; i < visible.end; ++i) {
      gui.PushId(i);
      auto item = s.Interact(
          items[i], GUIRole::MenuItem,
          { .key = "choice", .bounds = Rectf{ body.x, body.y + i * row - popup.offset, body.width, row } });
      s.hits[item.hit].collection = collection;
      s.hits[item.hit].row = i;
      if (item.activated) {
        choice = i;
        if (selected) {
          selected = i;
        }
      }
      rows.Submit(item, selected == i);
      gui.PopId();
    }
    rows.Finish();
    gui.EndGroup();
    if (choice) {
      gui.ClosePopup();
    }
    gui.EndPopup();
  }
  return choice;
}

std::optional<std::size_t> Choices(GUIContext &gui, detail::GUIState &s, std::string_view label,
                                   std::span<const std::string_view> items, GUIOptions options,
                                   std::optional<std::size_t> selected) {
  detail::Require(items.size() <= MaxChoices, "Too many GUI choices");
  if (selected) {
    auto value = items[*selected];
    detail::Require(label.size() <= detail::TextLimit - 3 &&
                        value.size() <= detail::TextLimit - 3 - label.size() &&
                        detail::ValidUtf8(value, false),
                    "Invalid GUI combo value");
  }
  options.disabled |= items.empty();
  auto button = s.Interact(label, GUIRole::Combo, options);
  gui.PushId(button.id);
  const auto choice = ChoicePopup(gui, s, button, button.rect, items, selected);
  const auto value = selected ? items[*selected] : std::string_view{};
  s.Describe(button, value, false, s.Top() == s.Id("choices"));
  s.Paint(button);
  ChoiceLabel(s, button, label, value);
  gui.PopId();
  return choice;
}

std::optional<CommandId> Commands(GUIContext &gui, detail::GUIState &s, std::string_view key, Rectf bounds,
                                  std::span<const Command> commands) {
  detail::Require(commands.size() <= 4096, "Too many GUI menu commands");
  if (commands.empty() || !gui.BeginPopup(key, bounds)) {
    return {};
  }
  auto &popup = s.popups.back();
  const auto &p = s.styles.back();
  const float row = RowHeight(p), inset = MenuInset(p);
  const Rectf area = detail::Inset(popup.bounds, inset, inset);
  const auto collection = gui.Id("menu-items");
  NavigateRows(s, collection, commands.size(), area.height, row, popup.offset, [&](std::size_t i) {
    return commands[i].enabled ? detail::Hash(detail::Hash(collection, commands[i].id), "action") : GUIId{};
  });
  auto body = s.Scroll(s.Id("menu-scroll"), area, commands.size() * row, popup.offset);
  const auto visible = VisibleGUIRows(commands.size(), row, popup.offset, body.height);
  std::optional<CommandId> result;
  gui.BeginGroup("menu-items", body);
  for (auto i = visible.first; i < visible.end; ++i) {
    const auto &command = commands[i];
    detail::Require(command.id && !command.label.empty() && command.label.size() <= 256,
                    "Invalid GUI command");
    gui.PushId(command.id);
    auto item = s.Interact(command.label, GUIRole::MenuItem,
                           { .key = "action",
                             .bounds = Rectf{ body.x, body.y + i * row - popup.offset, body.width, row },
                             .disabled = !command.enabled,
                             .shortcut = command.shortcut });
    s.hits[item.hit].collection = collection;
    s.hits[item.hit].row = i;
    s.Describe(item, {}, command.checked);
    MenuRow(s, item, command.checked, true);
    if (item.activated && !result) {
      result = command.id;
    }
    gui.PopId();
  }
  gui.EndGroup();
  if (result) {
    gui.ClosePopup();
  }
  gui.EndPopup();
  return result;
}
} // namespace

GUISplitButtonResult GUIContext::SplitButton(std::string_view label, std::span<const std::string_view> items,
                                             GUIOptions options) {
  if (items.empty()) {
    return { .activated = Button(label, options) };
  }
  constexpr std::string_view prefix = "More options for ";
  detail::Require(items.size() <= MaxChoices && label.size() <= detail::TextLimit - prefix.size(),
                  "Invalid GUI split button");
  auto &s = *state;
  detail::ButtonOptions(options);
  const auto p = detail::Override(Style(), options.style);
  const auto area = s.Next(options, p, detail::ControlHeight(p));
  // Reserve one flow cell and share an edge between the two independent hit targets.
  const auto width = std::min(area.width * .5f, detail::ControlHeight(p));
  options.bounds = Rectf{ area.x, area.y, area.width - width, area.height };
  const auto main = s.Interact(label, GUIRole::Button, options);
  s.Describe(main, {}, options.selected);
  PushId(main.id);
  options.bounds = Rectf{ area.x + main.rect.width, area.y, width, area.height };
  options.shortcut.reset();
  options.key = "more";
  const auto more = s.Interact(std::string(prefix).append(label), GUIRole::Combo, options);
  std::optional<std::size_t> selected;
  const auto choice = ChoicePopup(*this, s, more, area, items, selected);
  const bool open = s.Top() == Id("choices");
  s.Describe(more, {}, false, open);
  PopId();

  const auto ink = s.ButtonFace(main, options.variant, options.selected, area);
  s.ButtonCaption(main, label, ink, options.variant);
  const auto arrow = s.ButtonFace(more, options.variant, options.selected || open, area);
  auto glyph = detail::Inset(more.rect, std::max(0.f, (width - 10) * .5f), 0);
  Chevron(s, glyph, 0, arrow, open);
  s.lastBounds = area;
  s.lastId = main.id;
  s.lastHot = !open && (main.hovered || main.focused || more.hovered || more.focused);
  return { .activated = main.activated, .choice = choice };
}

std::optional<std::size_t> GUIContext::Dropdown(std::string_view label,
                                                std::span<const std::string_view> items, GUIOptions options) {
  return Choices(*this, *state, label, items, std::move(options), {});
}
bool GUIContext::Combo(std::string_view label, std::span<const std::string_view> items, std::size_t &selected,
                       GUIOptions options) {
  detail::Require(selected < items.size(), "Invalid GUI combo selection");
  auto choice = Choices(*this, *state, label, items, std::move(options), selected);
  if (choice && *choice != selected) {
    selected = *choice;
    return true;
  }
  return false;
}
bool GUIContext::ListBox(std::string_view key, Rectf bounds, std::span<const std::string_view> items,
                         std::size_t &selected, float &offset) {
  detail::Require(items.size() <= 10000000 && (items.empty() || selected < items.size()),
                  "Invalid GUI list selection");
  auto &s = *state;
  const auto initial = selected;
  auto p = Style();
  p.shadow = 0;
  const float row = RowHeight(p);
  const auto collection = Id(key);
  auto next =
      NavigateRows(s, collection, items.size(), bounds.height, row, offset, [collection](std::size_t i) {
        return detail::Hash(detail::Hash(collection, i), "list-row");
      });
  if (next) {
    selected = *next;
  }
  s.Surface(bounds, p);
  BeginScroll(key, bounds, items.size() * row, offset);
  s.Decorate(GUIRole::List, key, bounds);
  auto visible = VisibleGUIRows(items.size(), row, offset, bounds.height);
  const auto body = Available();
  auto &group = s.groups.back();
  const float stroke = detail::PixelStroke(p.borderWidth, s.input.scale);
  const auto surface = detail::PixelRect(bounds, s.input.scale);
  group.clip = detail::Clip(group.clip, detail::Inset(surface, stroke, stroke));
  auto rows = ChoiceRows(s);
  for (std::size_t i = visible.first; i < visible.end; ++i) {
    PushId(i);
    auto item =
        s.Interact(items[i], GUIRole::ListItem,
                   { .key = "list-row", .bounds = Rectf{ body.x, body.y + i * row, body.width, row } });
    s.hits[item.hit].collection = collection;
    s.hits[item.hit].row = i;
    if (item.activated) {
      selected = i;
    }
    rows.Submit(item, selected == i);
    PopId();
  }
  rows.Finish();
  EndGroup();
  s.redraw |= selected != initial;
  return selected != initial;
}
bool GUIContext::TreeItem(std::string_view label, unsigned depth, bool *expanded, GUIId &selected,
                          GUIOptions options) {
  detail::Require(depth <= 128, "Excessive GUI tree nesting");
  auto &s = *state;
  auto item = s.Interact(label, GUIRole::TreeItem, options, Flags{ GUIAction::Focus } | GUIAction::Activate,
                         RowHeight(detail::Override(Style(), options.style)));
  // Row scopes identify records. Navigation stays within the enclosing tree group.
  const auto collection = s.scopes[s.Current().scopeDepth];
  s.hits[item.hit].collection = collection;
  auto initial = selected;
  auto r = item.rect;
  const float indent = depth * 16.f;
  const float arrow = r.x + indent + 12;
  if (item.activated) {
    if (expanded && (!item.released || item.point.x < arrow + 10)) {
      *expanded = !*expanded;
    } else {
      selected = item.id;
    }
  }
  auto current = s.previous.end();
  for (const auto *event : item.events) {
    if (event->kind != detail::Kind::Key || !event->key.pressed) {
      continue;
    }
    const auto key = event->key.key;
    if (expanded && (key == Key::Right || key == Key::Left)) {
      *expanded = key == Key::Right;
    }
    if (key != Key::Up && key != Key::Down) {
      continue;
    }
    if (current == s.previous.end()) {
      current = std::ranges::find(s.previous, item.id, &detail::Hit::id);
    }
    const bool down = key == Key::Down;
    auto it = current;
    while (it != s.previous.end()) {
      if (!down && it == s.previous.begin()) {
        break;
      }
      it += down ? 1 : -1;
      if (it != s.previous.end() && it->role == GUIRole::TreeItem && it->collection == collection &&
          it->popup == s.Top() && it->actions && !it->rect.Empty()) {
        current = it;
        break;
      }
    }
  }
  if (current != s.previous.end() && current->id != item.id) {
    selected = current->id;
    Focus(selected);
    s.redraw = true;
  }
  const auto &p = item.style;
  s.Describe(item, {}, selected == item.id, expanded && *expanded);
  item.rect = detail::Inset(r, 0, 1);
  Highlight(s, item, selected == item.id);
  const auto ink = item.disabled ? p.disabledText : p.text;
  if (expanded && arrow + 6 < r.x + r.width && r.height >= 12) {
    auto t = s.Animate(detail::Hash(item.id, "arrow"), *expanded, s.theme.disclosure);
    const auto turn = Transform2D::Rotation(t * 1.57079633f);
    Point2f origin{ arrow, detail::Center(r).y };
    auto join = origin + turn.TransformVector({ 2, 0 });
    s.Line(origin + turn.TransformVector({ -2, -4 }), join, 1.5f, ink);
    s.Line(join, origin + turn.TransformVector({ -2, 4 }), 1.5f, ink);
  }
  r.x += indent + 24;
  r.width -= indent + 24 + p.padding.x;
  s.Text(label, r, p, ink);
  s.redraw |= selected != initial;
  return selected != initial;
}

Rectf GUITable::Cell(std::span<const GUIColumn> columns, std::size_t row, std::size_t column) const {
  detail::Require(row >= rows.first && row < rows.end && column < columns.size(),
                  "GUI table index is out of range");
  float x = body.x;
  for (std::size_t i = 0; i < column; ++i) {
    x += columns[i].width;
  }
  return { x, body.y + static_cast<float>(static_cast<double>(row) * rowHeight - offset),
           columns[column].width, rowHeight };
}

GUITable GUIContext::Table(std::string_view key, Rectf bounds, std::span<GUIColumn> columns, GUISort &sort,
                           std::size_t count, float rowHeight, float &offset) {
  detail::Require(detail::Valid(bounds) && !columns.empty() && columns.size() <= 1024 && rowHeight >= 1 &&
                      detail::Extent(rowHeight) && count <= 100000000,
                  "Invalid GUI table dimensions");
  auto &s = *state;
  auto style = Style();
  BeginGroup(key, bounds);
  s.Decorate(GUIRole::Table, key, bounds);
  const float row = RowHeight(style);
  bool changed = false;
  SingleSelection headers{ [&](const detail::Item &item, bool sorted) {
    s.Describe(item, sorted ? (sort.descending ? "Descending" : "Ascending") : "", sorted);
    s.Paint(item, sorted);
    auto content = detail::Inset(item.rect, 6, 0);
    const auto ink = item.disabled ? style.disabledText : style.text;
    if (sorted && !item.clip.Empty()) {
      Chevron(s, content, 4, ink, !sort.descending);
    }
    s.Text(s.elements[item.element].name, content, style, ink);
  } };
  float x = bounds.x;
  for (auto &column : columns) {
    detail::Require(column.id && column.width >= 32 && column.width <= 8192, "Invalid GUI column");
    PushId(column.id);
    auto item = s.Interact(column.title, GUIRole::Column,
                           { .key = "sort",
                             .bounds = Rectf{ x, bounds.y, column.width - 6, row },
                             .disabled = !column.sortable });
    if (item.activated) {
      sort = { column.id, sort.column == column.id && !sort.descending };
      changed = true;
    }
    auto resizer = s.Interact("Resize column", GUIRole::Splitter,
                              { .bounds = Rectf{ x + column.width - 6, bounds.y, 6, row } }, Adjust);
    if (resizer.held || resizer.released || resizer.steps) {
      column.width = std::clamp(column.width + resizer.delta.x + resizer.steps * 8, 32.f, 8192.f);
      item.rect.width = column.width - 6;
      resizer.rect.x = x + item.rect.width;
      for (auto *updated : { &item, &resizer }) {
        updated->clip = detail::Clip(s.Current().clip, updated->rect);
        s.hits[updated->hit].rect = s.elements[updated->element].bounds = updated->clip;
      }
      s.lastBounds = resizer.rect;
    }
    s.Describe(resizer, std::to_string(std::lround(column.width)));
    headers.Submit(item, sort.column == column.id);
    s.Box({ x + column.width - 4, bounds.y + 4, 2, row - 8 },
          resizer.focused || resizer.hovered ? style.focused : style.border);
    x += column.width;
    PopId();
  }
  headers.Finish();
  s.redraw |= changed;
  Rectf body{ bounds.x, bounds.y + row, bounds.width, std::max(0.f, bounds.height - row) };
  body = s.Scroll(Id("table-body"), body, count * rowHeight, offset);
  EndGroup();
  return { VisibleGUIRows(count, rowHeight, offset, body.height), body, offset, rowHeight, changed };
}

bool GUIContext::ColorPicker(std::string_view label, Color &value, GUIOptions options) {
  const auto before = value;
  auto &s = *state;
  auto field = s.Interact(label, GUIRole::Button, options);
  auto rect = field.rect;
  PushId(field.id);
  if (field.activated) {
    OpenPopup("picker");
  }
  const auto &style = s.styles.back();
  const float channelHeight = detail::SliderHeight(style) + 2 * style.margin.y;
  const float height = 4 * channelHeight + 3 * style.gap;
  const auto bounds =
      PopupBounds(rect, { 252, height + 2 * style.padding.y }, s.root, channelHeight + 2 * style.padding.y);
  if (!options.disabled && BeginPopup("picker", bounds)) {
    BeginScroll("Channels", Available(), height, s.popups.back().offset);
    auto channel = [&](std::string_view name, std::uint8_t &component) {
      float number = component;
      if (Slider(name, number, 0, 255)) {
        component = static_cast<std::uint8_t>(std::round(number));
      }
    };
    channel("Red", value.r);
    channel("Green", value.g);
    channel("Blue", value.b);
    channel("Alpha", value.a);
    EndGroup();
    EndPopup();
  }
  s.Describe(field, std::to_string(value.ToRGBA()), false, s.Top() == Id("picker"));
  s.Paint(field);
  const auto &p = field.style;
  auto content = detail::Inset(rect, p.padding.x, 0);
  auto swatch = detail::Inset(content, 0, p.padding.y);
  swatch.width = std::min(32.f, swatch.width * .25f);
  s.Box(swatch, value, std::min(p.radius, 4.f));
  content.x += swatch.width + p.gap;
  content.width -= swatch.width + p.gap;
  s.Text(label, content, p, field.disabled ? p.disabledText : p.text);
  PopId();
  return value != before;
}
void GUIContext::BeginToolbar(std::string_view key, unsigned count) {
  const auto height = std::max(32.f, detail::ControlHeight(Style()));
  BeginRow(key, count, height);
  state->Decorate(GUIRole::ToolBar, key, { Available().x, Available().y, Available().width, height });
}
void GUIContext::BeginMenuBar(std::string_view key, unsigned count) {
  const auto height = std::max(32.f, detail::ControlHeight(Style()));
  BeginRow(key, count, height);
  state->Decorate(GUIRole::MenuBar, key, { Available().x, Available().y, Available().width, height });
}
std::optional<CommandId> GUIContext::Menu(std::string_view label, std::span<const Command> commands,
                                          GUIOptions options) {
  auto &s = *state;
  options.disabled |= commands.empty();
  auto button = s.Interact(label, GUIRole::MenuItem, options);
  PushId(button.id);
  if (button.activated) {
    OpenPopup("menu");
  }
  auto result = options.disabled
                    ? std::optional<CommandId>{}
                    : Commands(*this, s, "menu", MenuBounds(button.rect, commands.size(), s), commands);
  const bool open = s.Top() == Id("menu");
  const auto ink = s.ButtonFace(button, GUIButtonStyle::Ghost, open);
  s.ButtonCaption(button, label, ink, GUIButtonStyle::Ghost);
  s.Describe(button, {}, false, open);
  PopId();
  return result;
}
std::optional<CommandId> GUIContext::ContextMenu(std::string_view key, Rectf bounds,
                                                 std::span<const Command> commands) {
  auto &s = *state;
  detail::Require(detail::Valid(bounds), "Invalid GUI context region");
  if (commands.empty()) {
    return {};
  }
  auto id = Id(key);
  auto area = detail::Clip(bounds, s.Current().clip);
  if (s.Current().popup == s.Top()) {
    for (auto &event : s.events) {
      if (event.claimed) {
        continue;
      }
      const bool keyboard =
          event.kind == detail::Kind::Key && event.key.key == Key::Menu && event.key.pressed;
      if (event.kind != detail::Kind::Context && !keyboard) {
        continue;
      }
      auto position = keyboard ? detail::Center(area) : event.point;
      auto layer = event.layer;
      if (keyboard && event.target) {
        auto hit = std::ranges::find(s.previous, event.target, &detail::Hit::id);
        if (hit == s.previous.end() || hit->popup != s.Top()) {
          continue;
        }
        position = detail::Center(hit->rect);
        layer = hit->layer;
      }
      if (layer <= s.Current().layer && area.Contains(position)) {
        s.Consume(event);
        OpenPopup(key);
        s.popups.back().bounds = MenuBounds({ position.x, position.y, 0, 0 }, commands.size(), s);
        break;
      }
    }
  }
  auto it = std::ranges::find(s.popups, id, &detail::Popup::id);
  if (it == s.popups.end()) {
    return {};
  }
  return Commands(*this, s, key, it->bounds, commands);
}
} // namespace dune
