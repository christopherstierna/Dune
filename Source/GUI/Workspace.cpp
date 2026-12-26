#include "Workspace.hpp"

#include "State.hpp"

#include <charconv>

namespace dune {
namespace {
constexpr unsigned Panels = 256;
constexpr unsigned Nodes = 2 * Panels - 1;
constexpr unsigned Depth = 32;
constexpr unsigned Bytes = 64 * 1024;

auto Invalid(std::string message = "Malformed GUI workspace") {
  return std::unexpected(Error{ ErrorCode::InvalidData, std::move(message) });
}
struct Keys {
  std::array<GUIId, Panels> values{};
  unsigned count{};
  bool Add(GUIId key) {
    if (!key || count == Panels ||
        std::find(values.begin(), values.begin() + count, key) != values.begin() + count) {
      return false;
    }
    values[count++] = key;
    return true;
  }
};
bool ValidPanels(std::span<const GUIId> panels) {
  Keys keys;
  return panels.size() <= Panels && std::ranges::all_of(panels, [&](auto key) { return keys.Add(key); });
}
struct Node {
  GUIId active{};
  unsigned start{}, count{};
  GUIAxis axis{};
  float ratio = .5f;
  unsigned first{}, second{};
};

// Parse into fixed storage. No untrusted count reaches a vector, allocation or recursive
// copy until the complete graph (including unreachable or multiply referenced nodes) is checked.
struct Snapshot {
  unsigned count{}, floats{};
  std::array<Node, Nodes> nodes{};
  std::array<GUIFloatingPanel, Panels> floating{};
  Keys keys;
  std::array<bool, Nodes> visited{};

  bool Walk(unsigned index, unsigned depth) {
    if (index >= count || depth > Depth || visited[index]) {
      return false;
    }
    visited[index] = true;
    const auto &node = nodes[index];
    if (node.count) {
      const auto begin = keys.values.begin() + node.start;
      const auto end = begin + node.count;
      return !node.first && !node.second && std::find(begin, end, node.active) != end;
    }
    return !node.active && node.ratio >= .05f && node.ratio <= .95f &&
           (node.axis == GUIAxis::Horizontal || node.axis == GUIAxis::Vertical) &&
           Walk(node.first, depth + 1) && Walk(node.second, depth + 1);
  }
  bool Validate() {
    if (count && (!Walk(0, 1) ||
                  std::find(visited.begin(), visited.begin() + count, false) != visited.begin() + count)) {
      return false;
    }
    for (unsigned i = 0; i < floats; ++i) {
      auto &panel = floating[i];
      if (!keys.Add(panel.panel) || !detail::Valid(panel.bounds) || panel.bounds.Empty()) {
        return false;
      }
    }
    return true;
  }
};

struct Reader {
  std::string_view input;
  std::string_view Token() {
    const auto start = input.find_first_not_of(" \t\r\n");
    if (start == input.npos) {
      input = {};
      return {};
    }
    input.remove_prefix(start);
    auto token = input.substr(0, input.find_first_of(" \t\r\n"));
    input.remove_prefix(token.size());
    return token;
  }
  template <class T> bool Read(T &number) {
    auto token = Token();
    if (token.empty() || token.size() > 32) {
      return false;
    }
    auto end = token.data() + token.size();
    auto result = std::from_chars(token.data(), end, number);
    return result.ec == std::errc{} && result.ptr == end;
  }
  bool Parse(Snapshot &data) {
    if (Token() != "DUNE-GUI" || Token() != "1" || !Read(data.count) || data.count > Nodes ||
        !Read(data.floats) || data.floats > Panels) {
      return false;
    }
    for (unsigned i = 0; i < data.count; ++i) {
      auto &node = data.nodes[i];
      auto type = Token();
      if (type == "T") {
        if (!Read(node.count) || !node.count || node.count > Panels - data.keys.count || !Read(node.active)) {
          return false;
        }
        node.start = data.keys.count;
        for (unsigned j = 0; j < node.count; ++j) {
          GUIId id{};
          if (!Read(id) || !data.keys.Add(id)) {
            return false;
          }
        }
      } else if (type == "H" || type == "V") {
        node.axis = type == "H" ? GUIAxis::Horizontal : GUIAxis::Vertical;
        if (!Read(node.ratio) || !Read(node.first) || !Read(node.second)) {
          return false;
        }
      } else {
        return false;
      }
    }
    for (unsigned i = 0; i < data.floats; ++i) {
      auto &panel = data.floating[i];
      auto &r = panel.bounds;
      if (Token() != "F" || !Read(panel.panel) || !Read(r.x) || !Read(r.y) || !Read(r.width) ||
          !Read(r.height)) {
        return false;
      }
    }
    return Token().empty() && data.Validate();
  }
};

bool Has(std::span<const GUIId> keys, GUIId key) {
  return std::ranges::find(keys, key) != keys.end();
}
bool Contains(const GUIWorkspace &space, GUIId key) {
  return std::ranges::any_of(space.nodes, [&](auto &node) { return Has(node.tabs, key); }) ||
         std::ranges::find(space.floating, key, &GUIFloatingPanel::panel) != space.floating.end();
}

// Prune leaves before rebuilding compact indices. Removing a sole child collapses its parent.
template <class Keep> GUIWorkspace Filter(const GUIWorkspace &space, Keep keep) {
  GUIWorkspace result;
  std::array<bool, Nodes> retained{};
  auto mark = [&](auto &self, unsigned index) -> bool {
    const auto &node = space.nodes[index];
    if (!node.tabs.empty()) {
      return retained[index] = std::ranges::any_of(node.tabs, keep);
    }
    const bool a = self(self, node.first), b = self(self, node.second);
    return retained[index] = a || b;
  };
  auto copy = [&](auto &self, unsigned index) -> unsigned {
    auto node = space.nodes[index];
    if (node.tabs.empty()) {
      if (!retained[node.first]) {
        return self(self, node.second);
      }
      if (!retained[node.second]) {
        return self(self, node.first);
      }
    }
    const auto position = static_cast<unsigned>(result.nodes.size());
    result.nodes.emplace_back();
    if (node.tabs.empty()) {
      node.first = self(self, node.first);
      node.second = self(self, node.second);
    } else {
      std::erase_if(node.tabs, [&](GUIId id) { return !keep(id); });
      if (!Has(node.tabs, node.active)) {
        node.active = node.tabs.front();
      }
    }
    result.nodes[position] = std::move(node);
    return position;
  };
  if (!space.nodes.empty() && mark(mark, 0)) {
    copy(copy, 0);
  }
  for (auto panel : space.floating) {
    if (keep(panel.panel)) {
      result.floating.push_back(panel);
    }
  }
  return result;
}
} // namespace

bool detail::ValidWorkspace(const GUIWorkspace &space) noexcept {
  if (space.nodes.size() > Nodes || space.floating.size() > Panels) {
    return false;
  }
  Snapshot data;
  data.count = static_cast<unsigned>(space.nodes.size());
  data.floats = static_cast<unsigned>(space.floating.size());
  for (unsigned i = 0; i < data.count; ++i) {
    const auto &node = space.nodes[i];
    if (node.tabs.size() > Panels - data.keys.count) {
      return false;
    }
    data.nodes[i] = { node.active, data.keys.count, static_cast<unsigned>(node.tabs.size()),
                      node.axis,   node.ratio,      node.first,
                      node.second };
    for (GUIId id : node.tabs) {
      if (!data.keys.Add(id)) {
        return false;
      }
    }
  }
  std::ranges::copy(space.floating, data.floating.begin());
  return data.Validate();
}

std::expected<GUIWorkspace, Error> ResetGUIWorkspace(std::span<const GUIId> panels) {
  if (!ValidPanels(panels)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected up to 256 unique panel IDs" });
  }
  GUIWorkspace result;
  if (!panels.empty()) {
    result.nodes.push_back({ { panels.begin(), panels.end() }, panels.front() });
  }
  return result;
}

std::expected<void, Error> DockGUIPanel(GUIWorkspace &space, GUIId panel, GUIId target, GUIDockSide side,
                                        unsigned index) {
  if (!detail::ValidWorkspace(space)) {
    return Invalid();
  }
  if (!panel || panel == target || side < GUIDockSide::Center || side > GUIDockSide::Bottom) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI panel or dock side" });
  }
  auto next = Filter(space, [panel](GUIId id) { return id != panel; });
  auto &nodes = next.nodes;
  auto it = std::ranges::find_if(nodes, [target](const auto &node) { return Has(node.tabs, target); });
  if (!target && nodes.empty()) {
    nodes.push_back({ { panel }, panel });
  } else if (it == nodes.end()) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Dock target is not a docked panel" });
  } else if (side == GUIDockSide::Center) {
    it->tabs.insert(it->tabs.begin() + std::min<std::size_t>(index, it->tabs.size()), panel);
    it->active = panel;
  } else {
    auto original = std::move(*it);
    const bool before = side == GUIDockSide::Left || side == GUIDockSide::Top;
    const auto axis =
        side == GUIDockSide::Left || side == GUIDockSide::Right ? GUIAxis::Horizontal : GUIAxis::Vertical;
    const auto first = static_cast<unsigned>(nodes.size());
    *it = { .axis = axis, .first = first + (before ? 0u : 1u), .second = first + (before ? 1u : 0u) };
    nodes.push_back({ { panel }, panel });
    nodes.push_back(std::move(original));
  }
  if (!detail::ValidWorkspace(next)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Dock tree size or depth exceeded" });
  }
  space = std::move(next);
  return {};
}
std::expected<void, Error> FloatGUIPanel(GUIWorkspace &space, GUIId panel, Rectf bounds) {
  if (!detail::ValidWorkspace(space)) {
    return Invalid();
  }
  if (!panel || !detail::Valid(bounds) || bounds.Empty()) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid floating GUI panel" });
  }
  auto next = Filter(space, [panel](GUIId id) { return id != panel; });
  next.floating.push_back({ panel, bounds });
  if (!detail::ValidWorkspace(next)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many panels" });
  }
  space = std::move(next);
  return {};
}

std::expected<std::string, Error> SaveGUIWorkspace(const GUIWorkspace &space) {
  if (!detail::ValidWorkspace(space)) {
    return Invalid();
  }
  std::string text = "DUNE-GUI 1";
  auto number = [&](auto value) {
    char buffer[48];
    auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    text += ' ';
    text.append(buffer, result.ptr);
  };
  number(space.nodes.size());
  number(space.floating.size());
  for (const auto &node : space.nodes) {
    if (!node.tabs.empty()) {
      text += "\nT";
      number(node.tabs.size());
      number(node.active);
      for (auto key : node.tabs) {
        number(key);
      }
    } else {
      text += node.axis == GUIAxis::Horizontal ? "\nH" : "\nV";
      number(node.ratio);
      number(node.first);
      number(node.second);
    }
  }
  for (const auto &panel : space.floating) {
    text += "\nF";
    number(panel.panel);
    number(panel.bounds.x);
    number(panel.bounds.y);
    number(panel.bounds.width);
    number(panel.bounds.height);
  }
  text += '\n';
  return text;
}

std::expected<GUIWorkspace, Error> RestoreGUIWorkspace(std::string_view snapshot,
                                                       std::span<const GUIId> panels, Size2f size) {
  if (snapshot.size() > Bytes) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "GUI workspace exceeds 64 KiB" });
  }
  if (!ValidPanels(panels) || !detail::Valid(size) || !size.x || !size.y) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI panel list or workspace extent" });
  }
  Snapshot data;
  if (!Reader{ snapshot }.Parse(data)) {
    return Invalid();
  }
  GUIWorkspace raw;
  for (unsigned i = 0; i < data.count; ++i) {
    const auto &node = data.nodes[i];
    const auto *first = data.keys.values.data() + node.start;
    raw.nodes.push_back(
        { { first, first + node.count }, node.active, node.axis, node.ratio, node.first, node.second });
  }
  raw.floating.assign(data.floating.begin(), data.floating.begin() + data.floats);
  const auto keep = [panels](GUIId id) { return Has(panels, id); };
  const bool complete =
      std::all_of(data.keys.values.begin(), data.keys.values.begin() + data.keys.count, keep);
  auto result = complete ? std::move(raw) : Filter(raw, keep);
  for (auto &panel : result.floating) {
    panel.bounds = detail::Fit(panel.bounds, { 0, 0, size.x, size.y });
  }
  for (auto key : panels) {
    if (Contains(result, key)) {
      continue;
    }
    if (result.nodes.empty()) {
      result.nodes.push_back({ { key }, key });
    } else {
      auto leaf = std::ranges::find_if(result.nodes, [](const auto &node) { return !node.tabs.empty(); });
      leaf->tabs.push_back(key);
    }
  }
  return result;
}
} // namespace dune
