#include "State.hpp"

#include <ranges>
#include <set>

namespace dune {
namespace {
constexpr float Header = 32;
constexpr float Pitch = 25;
constexpr float Radius = 5;

struct Endpoint {
  GUIId node, type;
  Point2f position;
  bool output;
};

std::array<Point2f, 4> Curve(Point2f a, Point2f b) {
  const Vector2f tangent{ std::max(28.f, std::abs(b.x - a.x) * .46f), 0 };
  return { a, a + tangent, b - tangent, b };
}
bool Near(Point2f point, const std::array<Point2f, 4> &curve) {
  Point2f from = curve.front();
  for (int i = 1; i <= 32; ++i) {
    const float t = i / 32.f, u = 1 - t;
    const auto to = curve[0] * (u * u * u) + curve[1] * (3 * t * u * u) + curve[2] * (3 * t * t * u) +
                    curve[3] * (t * t * t);
    const auto d = to - from;
    const float fraction = std::clamp(Dot(point - from, d) / std::max(.0001f, Dot(d, d)), 0.f, 1.f);
    if (Distance(point, from + d * fraction) <= 5) {
      return true;
    }
    from = to;
  }
  return false;
}
bool Has(std::span<const GUIId> ids, GUIId id) {
  return std::ranges::find(ids, id) != ids.end();
}
Rectf Rectangle(Point2f a, Point2f b) {
  return { std::min(a.x, b.x), std::min(a.y, b.y), std::abs(a.x - b.x), std::abs(a.y - b.y) };
}
} // namespace

Rectf GUINode::Bounds() const noexcept {
  return { position.x, position.y, width, Header + 10 + Pitch * std::max(inputs.size(), outputs.size()) };
}

Point2f GUIPinPosition(const GUINode &node, bool output, std::size_t index) {
  detail::Require(node.width >= 64 && node.width <= 1e5f &&
                      index < (output ? node.outputs.size() : node.inputs.size()) && index < 16384 &&
                      detail::Valid(node.Bounds()),
                  "Invalid GUI node or pin index");
  return node.position + Point2f{ output ? node.width : 0, Header + Pitch * (index + .5f) };
}

GUIGraphEdit GUIContext::NodeEditor(std::string_view key, Rectf bounds, GUIViewport &view,
                                    std::span<const GUINode> nodes, std::span<const GUILink> links,
                                    std::span<const GUIId> selected) {
  auto &s = *state;
  detail::Require(detail::Valid(bounds) && view.zoom >= .25f && view.zoom <= 4 &&
                      std::abs(view.pan.x) <= 1e7f && std::abs(view.pan.y) <= 1e7f && nodes.size() <= 4096 &&
                      links.size() <= 16384 && selected.size() <= nodes.size(),
                  "Invalid GUI graph dimensions");
  std::unordered_map<GUIId, Endpoint> pins;
  std::unordered_set<GUIId> ids;
  for (const auto &node : nodes) {
    detail::Require(node.id && ids.insert(node.id).second && node.title.size() <= 1024 &&
                        detail::ValidUtf8(node.title, false) && node.width >= 64 && node.width <= 1e5f &&
                        node.inputs.size() <= 16384 - pins.size() &&
                        node.outputs.size() <= 16384 - pins.size() - node.inputs.size() &&
                        detail::Valid(node.Bounds()),
                    "Invalid GUI node");
    for (bool output : { false, true }) {
      auto port = output ? node.outputs : node.inputs;
      for (std::size_t i = 0; i < port.size(); ++i) {
        auto &pin = port[i];
        detail::Require(
            pin.id && pin.type && pin.label.size() <= 1024 && detail::ValidUtf8(pin.label, false) &&
                pins.emplace(pin.id, Endpoint{ node.id, pin.type, GUIPinPosition(node, output, i), output })
                    .second,
            "Invalid GUI pin");
      }
    }
  }
  std::set<std::pair<GUIId, GUIId>> edges;
  for (const auto &link : links) {
    detail::Require(pins.contains(link.output) && pins.contains(link.input) && pins.at(link.output).output &&
                        !pins.at(link.input).output &&
                        pins.at(link.output).type == pins.at(link.input).type &&
                        pins.at(link.output).node != pins.at(link.input).node &&
                        edges.emplace(link.output, link.input).second,
                    "Invalid GUI graph edge");
  }
  std::unordered_set<GUIId> selectionIds;
  for (auto id : selected) {
    detail::Require(ids.contains(id) && selectionIds.insert(id).second, "Invalid selected GUI node");
  }

  GUIGraphEdit edit;
  auto canvas = s.Interact(key, GUIRole::Canvas, { .bounds = bounds },
                           Flags{ GUIAction::Focus } | GUIAction::Increment | GUIAction::Decrement);
  if (canvas.clip.Empty()) {
    return edit;
  }
  auto &gesture = s.node;
  const auto &p = canvas.style;
  auto zoom = [&](Point2f point, float factor) {
    auto anchor = view.ToGraph(bounds, point);
    view.zoom = std::clamp(view.zoom * factor, .25f, 4.f);
    view.pan += point - view.ToClient(bounds, anchor);
  };
  if (s.Current().popup == s.Top()) {
    for (auto &event : s.events) {
      if (event.kind == detail::Kind::Wheel && !event.claimed &&
          (!event.target || event.target == canvas.id) && canvas.clip.Contains(event.point)) {
        zoom(event.point, std::exp(std::clamp(event.delta.y * .005f, -2.f, 2.f)));
        s.Consume(event);
      }
    }
  }
  auto point = [&](Point2f position) { return view.ToClient(bounds, position); };
  auto rect = [&](const GUINode &node) {
    auto r = node.Bounds();
    auto top = point(node.position);
    return Rectf{ top.x, top.y, r.width * view.zoom, r.height * view.zoom };
  };
  auto pinAt = [&](Point2f pos) {
    GUIId nearest = 0;
    float best = std::max(8.f, Radius * view.zoom + 3);
    for (const auto &[id, pin] : pins) {
      auto distance = Distance(pos, point(pin.position));
      if (distance < best) {
        best = distance;
        nearest = id;
      }
    }
    return nearest;
  };
  auto linkPair = [&](GUIId a, GUIId b) -> std::optional<GUILink> {
    if (!pins.contains(a) || !pins.contains(b)) {
      return {};
    }
    const auto &start = pins.at(a), &end = pins.at(b);
    if (start.output == end.output || start.node == end.node || start.type != end.type) {
      return {};
    }
    GUILink link = start.output ? GUILink{ a, b } : GUILink{ b, a };
    if (edges.contains({ link.output, link.input })) {
      return {};
    }
    return link;
  };
  Vector2f nudge{};
  for (auto *event : canvas.events) {
    if (event->kind == detail::Kind::Action) {
      zoom(detail::Center(bounds), event->action == GUIAction::Increment ? 1.1f : 1 / 1.1f);
    }
    if (event->kind != detail::Kind::Key || !event->key.pressed) {
      continue;
    }
    switch (event->key.key) {
    case Key::Delete:
    case Key::Backspace:
      edit.remove.assign(selected.begin(), selected.end());
      break;
    case Key::Left:
      --nudge.x;
      break;
    case Key::Right:
      ++nudge.x;
      break;
    case Key::Up:
      --nudge.y;
      break;
    case Key::Down:
      ++nudge.y;
      break;
    case Key::Equal:
      zoom(detail::Center(bounds), 1.1f);
      break;
    case Key::Minus:
      zoom(detail::Center(bounds), 1 / 1.1f);
      break;
    case Key::Escape:
      s.pendingPin = s.pendingCanvas = 0;
      break;
    default:
      break;
    }
  }
  if (canvas.pressed) {
    gesture = {};
    gesture.canvas = canvas.id;
    gesture.panning =
        std::ranges::any_of(canvas.events, [](auto *e) { return e->kind == detail::Kind::Press && e->pan; });
    if (!gesture.panning) {
      gesture.pin = pinAt(canvas.origin);
      if (!gesture.pin) {
        for (const auto &node : std::views::reverse(nodes)) {
          if (rect(node).Contains(canvas.origin)) {
            gesture.node = node.id;
            if (selectionIds.contains(node.id)) {
              gesture.selection = selectionIds;
            } else {
              gesture.selection = { node.id };
              edit.selection = std::vector{ node.id };
            }
            break;
          }
        }
        if (!gesture.node) {
          for (auto link : links) {
            if (Near(canvas.origin,
                     Curve(point(pins.at(link.output).position), point(pins.at(link.input).position)))) {
              gesture.link = link;
              break;
            }
          }
          gesture.selecting = !gesture.link;
        }
      }
    }
  }
  Vector2f movement{};
  std::optional<Rectf> selection;
  if (gesture.canvas == canvas.id && (canvas.held || canvas.released)) {
    if (gesture.panning) {
      view.pan += canvas.delta;
    } else if (gesture.selecting) {
      selection = Rectangle(canvas.origin, canvas.point);
      if (canvas.released) {
        edit.selection.emplace();
        for (const auto &node : nodes) {
          if (Intersection(rect(node), *selection)) {
            edit.selection->push_back(node.id);
          }
        }
      }
    } else if (gesture.link && canvas.released && !canvas.dragged) {
      if (std::ranges::find(links, *gesture.link) != links.end()) {
        edit.disconnect = gesture.link;
      }
    } else if (gesture.pin && canvas.released) {
      if (canvas.clip.Contains(canvas.point)) {
        edit.connect = linkPair(gesture.pin, pinAt(canvas.point));
      }
      edit.rejected = !edit.connect;
    } else if (gesture.node && ids.contains(gesture.node)) {
      movement = (canvas.point - canvas.origin) / view.zoom;
      if (canvas.released && canvas.dragged) {
        for (const auto &node : nodes) {
          if (gesture.selection.contains(node.id)) {
            edit.moves.push_back({ node.id, node.position + movement });
          }
        }
      }
    }
  }
  // Key repeats in one frame describe a single new position per node. A completed drag takes priority.
  if (edit.moves.empty() && nudge != Vector2f{}) {
    for (const auto &node : nodes) {
      if (selectionIds.contains(node.id)) {
        edit.moves.push_back({ node.id, node.position + nudge });
      }
    }
  }
  view.pan.x = std::clamp(view.pan.x, -1e7f, 1e7f);
  view.pan.y = std::clamp(view.pan.y, -1e7f, 1e7f);
  s.Describe(canvas, std::to_string(static_cast<unsigned>(view.zoom * 100)) + "%");
  BeginGroup(key, bounds);
  s.Box(bounds, p.background);
  float step = 24 * view.zoom;
  // Bound grid density on extreme viewports.
  step = std::max(step, std::max(bounds.width, bounds.height) / 1024);
  for (unsigned axis = 0; axis < 2; ++axis) {
    const float extent = axis ? bounds.height : bounds.width;
    const float start = std::fmod(view.pan[axis], step);
    const auto count = static_cast<unsigned>(std::ceil(std::max(0.f, extent - start) / step));
    for (unsigned index = 0; index < count; ++index) {
      const auto i = start + step * index;
      Rectf line = axis ? Rectf{ bounds.x, bounds.y + i, bounds.width, 1 }
                        : Rectf{ bounds.x + i, bounds.y, 1, bounds.height };
      s.Box(line, detail::Alpha(p.border, .31f));
    }
  }
  auto offset = [&](GUIId id) {
    return gesture.canvas == canvas.id && gesture.selection.contains(id) ? movement * view.zoom : Vector2f{};
  };
  auto endpoint = [&](GUIId id) {
    auto &pin = pins.at(id);
    return point(pin.position) + offset(pin.node);
  };
  auto drawLink = [&](Point2f a, Point2f b, Color color) {
    s.Add({ .kind = GUIDrawKind::Bezier,
            .clip = canvas.clip,
            .color = color,
            .radius = 2.5f,
            .points = Curve(a, b) });
  };
  for (auto link : links) {
    drawLink(endpoint(link.output), endpoint(link.input), p.accent);
  }
  if (s.pendingCanvas == canvas.id && !pins.contains(s.pendingPin)) {
    s.pendingCanvas = s.pendingPin = 0;
  }
  for (const auto &node : nodes) {
    auto r = rect(node);
    auto delta = offset(node.id);
    r.x += delta.x;
    r.y += delta.y;
    if (detail::Clip(detail::Inset(r, -24, -24), canvas.clip).Empty()) {
      continue;
    }
    PushId(node.id);
    auto item = s.Interact(node.title, GUIRole::Node, { .key = "node", .bounds = r });
    if (item.activated) {
      edit.selection = std::vector{ node.id };
    }
    const bool chosen = edit.selection ? Has(*edit.selection, node.id) : selectionIds.contains(node.id);
    s.Describe(item, {}, chosen);
    auto panel = p;
    if (chosen || item.focused) {
      panel.border = p.focused;
      panel.borderWidth = std::max(p.borderWidth, p.highContrast ? 3.f : 2.f);
    }
    s.Surface(r, panel);
    auto font = p;
    font.fontSize = std::clamp(p.fontSize * view.zoom, 6.f, 256.f);
    const auto top = detail::PixelRect({ r.x, r.y, r.width, Header * view.zoom }, s.input.scale);
    const auto inset =
        detail::PixelStroke(std::max(panel.borderWidth, std::min(4.f, top.height * .12f)), s.input.scale);
    const auto header = detail::Inset(top, inset, inset);
    s.Box(header, chosen ? p.selected : p.normal, std::max(0.f, p.radius - inset * .5f));
    s.Text(node.title, detail::Inset(header, 5, 0), font, p.text, GUIAlign::Center);
    for (bool output : { false, true }) {
      for (const auto &pin : output ? node.outputs : node.inputs) {
        auto center = endpoint(pin.id);
        const float radius = std::max(3.f, Radius * view.zoom);
        Rectf dot{ center.x - radius, center.y - radius, radius * 2, radius * 2 };
        PushId(pin.id);
        auto port =
            s.Interact(pin.label, GUIRole::Pin, { .key = "pin", .bounds = detail::Inset(dot, -3, -3) });
        if (port.activated) {
          if (s.pendingCanvas == canvas.id && s.pendingPin) {
            edit.connect = linkPair(s.pendingPin, pin.id);
            edit.rejected = !edit.connect;
            s.pendingCanvas = s.pendingPin = 0;
          } else {
            s.pendingCanvas = canvas.id;
            s.pendingPin = pin.id;
          }
        }
        const bool armed = s.pendingCanvas == canvas.id && s.pendingPin == pin.id;
        s.Describe(port, output ? "Output" : "Input", armed);
        s.Oval(detail::Inset(dot, -2, -2), port.focused || armed ? p.focused : p.surface);
        s.Oval(dot, output ? p.accent : p.secondary);
        const float margin = radius + 8;
        auto label = Rectf{ output ? r.x + r.width * .5f : r.x + margin, center.y - Pitch * .5f * view.zoom,
                            r.width * .5f - margin, Pitch * view.zoom };
        s.Text(pin.label, label, font, p.secondary, output ? GUIAlign::End : GUIAlign::Start);
        PopId();
      }
    }
    PopId();
  }
  if (canvas.held && gesture.canvas == canvas.id && gesture.pin && pins.contains(gesture.pin)) {
    const auto id = pinAt(canvas.point);
    const auto color = id && !linkPair(gesture.pin, id) ? p.danger : p.accent;
    auto start = endpoint(gesture.pin), end = id ? endpoint(id) : canvas.point;
    if (!pins.at(gesture.pin).output) {
      std::swap(start, end);
    }
    drawLink(start, end, color);
  }
  if (selection) {
    s.Box(*selection, detail::Alpha(p.accent, .16f));
    s.Border(*selection, p.focused);
  }
  if (canvas.focused) {
    s.Border(bounds, p.focused);
  }
  EndGroup();
  s.lastId = canvas.id;
  s.lastBounds = bounds;
  return edit;
}
} // namespace dune
