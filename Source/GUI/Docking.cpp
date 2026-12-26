#include "State.hpp"
#include "Workspace.hpp"

namespace dune {
namespace {
struct Leaf {
  GUIDockNode *node;
  Rectf rect;
};
struct Target {
  GUIId panel{};
  GUIDockSide side{};
  unsigned index = 256;
  Rectf preview{};
};

Target Destination(const detail::DockGesture &drag, Point2f pointer, std::span<const Leaf> leaves,
                   bool floating, float titleHeight) {
  for (const auto &[node, r] : leaves) {
    if (!r.Contains(pointer)) {
      continue;
    }
    const float x = (pointer.x - r.x) / r.width;
    const float y = (pointer.y - r.y) / r.height;
    const auto source = std::ranges::find(node->tabs, drag.panel);
    if (source != node->tabs.end() && node->tabs.size() == 1) {
      continue;
    }
    GUIId target = node->active;
    if (target == drag.panel) {
      target = node->tabs.front() == drag.panel ? node->tabs[1] : node->tabs.front();
    }
    if (pointer.y - r.y < titleHeight) {
      const float tabWidth = r.width / node->tabs.size();
      auto index = std::min(static_cast<unsigned>(node->tabs.size()),
                            static_cast<unsigned>(x * node->tabs.size() + .5f));
      Rectf marker{ std::clamp(r.x + tabWidth * index - 2, r.x, r.x + std::max(0.f, r.width - 4)), r.y, 4,
                    std::min(r.height, titleHeight) };
      if (source != node->tabs.end() && index > static_cast<unsigned>(source - node->tabs.begin())) {
        --index;
      }
      return { target, GUIDockSide::Center, index, marker };
    }
    // A band around the center remains free for floating. A small center target tabs the panel.
    auto side = GUIDockSide::Center;
    auto preview = r;
    if (x < .19f) {
      side = GUIDockSide::Left;
      preview.width *= .5f;
    } else if (x > .81f) {
      side = GUIDockSide::Right;
      preview.width *= .5f;
      preview.x += preview.width;
    } else if (y < .22f) {
      side = GUIDockSide::Top;
      preview.height *= .5f;
    } else if (y > .8f) {
      side = GUIDockSide::Bottom;
      preview.height *= .5f;
      preview.y += preview.height;
    } else if ((floating || source != node->tabs.end()) &&
               (std::abs(x - .5f) > .12f || std::abs(y - .5f) > .12f)) {
      continue;
    }
    return { target, side, 256, preview };
  }
  return {};
}
} // namespace

std::expected<std::vector<GUIPanelPlacement>, Error> GUIContext::DockSpace(std::string_view key, Rectf bounds,
                                                                           GUIWorkspace &space,
                                                                           std::span<const GUIPanel> panels) {
  auto &s = *state;
  if (!detail::Valid(bounds) || bounds.Empty() || panels.size() > 256 || !detail::ValidWorkspace(space)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI dock layout" });
  }
  std::unordered_map<GUIId, std::string_view> names;
  for (const auto &panel : panels) {
    if (!panel.id || panel.title.empty() || panel.title.size() > 1024 ||
        !detail::ValidUtf8(panel.title, false) || !names.emplace(panel.id, panel.title).second) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI panel ID or title" });
    }
  }
  for (const auto &node : space.nodes) {
    for (auto id : node.tabs) {
      if (!names.contains(id)) {
        return std::unexpected(Error{ ErrorCode::InvalidArgument, "Missing GUI panel title" });
      }
    }
  }
  for (const auto &panel : space.floating) {
    if (!names.contains(panel.panel)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Missing GUI panel title" });
    }
  }
  auto id = Id(key);
  BeginGroup(key, bounds);
  auto p = Style();
  const float titleHeight = detail::TabHeight(p);
  std::vector<Leaf> leaves;
  auto visit = [&](auto &self, unsigned index, Rectf area) -> void {
    auto &node = space.nodes[index];
    if (!node.tabs.empty()) {
      leaves.push_back({ &node, area });
      return;
    }
    PushId(index);
    auto split = Split("Dock divider", area, node.axis, node.ratio);
    PopId();
    self(self, node.first, split.first);
    self(self, node.second, split.second);
  };
  if (!space.nodes.empty()) {
    visit(visit, 0, bounds);
  }
  std::vector<GUIPanelPlacement> result;
  bool active = false, released = false, dragging = false, fromFloat = false;
  Point2f origin{}, point{};
  auto tab = [&](GUIId panel, Rectf rect, Rectf area, bool floating) {
    PushId(panel);
    auto item = s.Interact(names.at(panel), GUIRole::Tab, { .key = "dock-tab", .bounds = rect });
    if (item.pressed) {
      s.dock = { id, panel, area };
    }
    if (s.dock.space == id && s.dock.panel == panel && (item.held || item.released)) {
      active = true;
      released = item.released;
      dragging = item.dragged;
      origin = item.origin;
      point = item.point;
      fromFloat = floating;
    }
    PopId();
    return item;
  };
  for (auto &[node, r] : leaves) {
    s.Box(r, p.surface, p.radius);
    s.Block(r);
    const auto first = s.elements.size();
    const float h = std::min(r.height, titleHeight);
    const Rectf strip{ r.x, r.y, r.width, h };
    for (std::size_t i = 0; i < node->tabs.size(); ++i) {
      auto panel = node->tabs[i];
      auto item = tab(panel, detail::TabBounds(strip, i, node->tabs.size()), r, false);
      auto destination = item.TabDestination(i, node->tabs.size());
      const auto chosen = destination ? node->tabs[*destination] : panel;
      if (destination) {
        Focus(detail::Hash(detail::Hash(s.scopes.back(), chosen), "dock-tab"));
      }
      if ((item.activated && !item.dragged) || destination) {
        s.redraw |= node->active != chosen;
        node->active = chosen;
      }
    }
    const auto selected = std::ranges::find(node->tabs, node->active) - node->tabs.begin();
    s.TabStrip(strip, p, first, selected, detail::TabStyle::Dock);
    if (!r.Empty() && r.height > h) {
      result.push_back({ node->active, { r.x, r.y + h, r.width, r.height - h }, s.Current().layer });
    }
  }
  unsigned layer = 2;
  for (auto &panel : space.floating) {
    auto r = panel.bounds;
    r.x += bounds.x;
    r.y += bounds.y;
    r = detail::Fit(r, bounds);
    s.Push(detail::Hash(id, "float"), bounds, {}, layer);
    auto background = s.hits.size();
    s.Block(r);
    auto handle = [&] { return AnchorGUI(r, { 15, 15 }, GUIAlign::End, GUIAlign::End); };
    PushId(panel.panel);
    auto grip = s.Interact("Resize", GUIRole::Splitter, { .bounds = handle() },
                           Flags{ GUIAction::Focus } | GUIAction::Increment | GUIAction::Decrement);
    PopId();
    if (grip.held || grip.released || grip.steps) {
      r.width = std::max(100.f, r.width + grip.delta.x + 8 * grip.steps);
      r.height = std::max(70.f, r.height + grip.delta.y + 8 * grip.steps);
      r = detail::Fit(r, bounds);
      s.hits[background].rect = detail::Clip(s.Current().clip, r);
      s.hits[grip.hit].rect = s.elements[grip.element].bounds = detail::Clip(s.Current().clip, handle());
      s.redraw = true;
    }
    s.Surface(r, p);
    const float h = std::min(r.height, titleHeight);
    const Rectf strip{ r.x, r.y, r.width, h };
    tab(panel.panel, strip, r, true);
    s.TabStrip(strip, p, s.elements.size() - 1, 0, detail::TabStyle::Dock);
    panel.bounds = { r.x - bounds.x, r.y - bounds.y, r.width, r.height };
    s.Line({ r.x + r.width - 12, r.y + r.height - 4 }, { r.x + r.width - 4, r.y + r.height - 12 }, 2,
           grip.focused ? p.focused : p.secondary);
    if (r.height > h + 15) {
      result.push_back({ panel.panel, { r.x, r.y + h, r.width, r.height - h - 15 }, layer });
    }
    s.Pop(false);
    ++layer;
  }
  if (active && fromFloat && released && !dragging) {
    auto panel = std::ranges::find(space.floating, s.dock.panel, &GUIFloatingPanel::panel);
    if (panel != space.floating.end() && panel + 1 != space.floating.end()) {
      std::rotate(panel, panel + 1, space.floating.end());
      s.redraw = true;
    }
  }
  if (active && dragging) {
    auto destination = Destination(s.dock, point, leaves, fromFloat, titleHeight);
    // The last docked tab can float too. Keep a way back when there is no leaf to target.
    const auto center = detail::Center(bounds);
    const bool root =
        leaves.empty() && bounds.Contains(point) &&
        (point.y - bounds.y < titleHeight || (std::abs(point.x - center.x) <= .15f * bounds.width &&
                                              std::abs(point.y - center.y) <= .15f * bounds.height));
    if (root) {
      destination.preview = bounds;
    }
    Rectf floated = s.dock.bounds;
    if (fromFloat) {
      floated.x += point.x - origin.x;
      floated.y += point.y - origin.y;
    } else {
      floated.width = std::clamp(floated.width, 200.f, 410.f);
      floated.height = std::clamp(floated.height, 140.f, 340.f);
      floated.x = point.x - floated.width * .5f;
      floated.y = point.y - titleHeight * .5f;
    }
    floated = detail::Fit(floated, bounds);
    if (released) {
      const GUIId panel = s.dock.panel;
      floated.x -= bounds.x;
      floated.y -= bounds.y;
      auto update = (root || destination.panel)
                        ? DockGUIPanel(space, panel, destination.panel, destination.side, destination.index)
                        : FloatGUIPanel(space, panel, floated);
      if (!update) {
        s.ErrorOnce(update.error());
      }
      s.redraw = true;
    } else {
      s.Push(detail::Hash(id, "dock-preview"), bounds, {}, detail::PreviewLayer);
      const auto preview = root || destination.panel ? destination.preview : floated;
      s.Box(preview, detail::Alpha(p.accent, .24f), p.radius);
      s.Border(preview, p.focused, 2);
      s.Text(names.at(s.dock.panel), preview, p, p.text, GUIAlign::Center);
      s.Pop(false);
    }
  }
  EndGroup();
  return result;
}

void GUIContext::BeginDockPanel(const GUIPanelPlacement &placement) {
  auto &s = *state;
  s.Check();
  detail::Require(placement.panel && placement.layer < detail::PreviewLayer, "Invalid GUI dock panel");
  s.Push(detail::Hash(s.scopes.back(), placement.panel), placement.bounds,
         detail::PanelPadding(s.styles.back()), placement.layer);
  s.Block(placement.bounds);
  s.Box(placement.bounds, s.styles.back().surface, s.styles.back().radius);
}
} // namespace dune
