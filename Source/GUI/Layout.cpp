#include "State.hpp"

namespace dune {
using detail::Require;
Rectf AnchorGUI(Rectf bounds, Size2f size, GUIAlign horizontal, GUIAlign vertical, Size2f margin) {
  Require(detail::Valid(bounds) && detail::Valid(size) && detail::Valid(margin), "Invalid GUI anchor");
  auto rect = detail::Inset(bounds, margin.x, margin.y);
  auto align = [](float &position, float &extent, float wanted, GUIAlign direction) {
    Require(direction >= GUIAlign::Start && direction <= GUIAlign::Stretch, "Invalid GUI alignment");
    if (direction != GUIAlign::Stretch) {
      wanted = std::min(wanted, extent);
      if (direction == GUIAlign::Center) {
        position += (extent - wanted) * .5f;
      }
      if (direction == GUIAlign::End) {
        position += extent - wanted;
      }
      extent = wanted;
    }
  };
  align(rect.x, rect.width, size.x, horizontal);
  align(rect.y, rect.height, size.y, vertical);
  return rect;
}

std::vector<Rectf> ArrangeGUI(Rectf bounds, GUIAxis axis, std::span<const GUITrack> tracks, float gap,
                              Size2f padding) {
  Require(tracks.size() <= 65536 && detail::Valid(bounds) && detail::Valid(padding) && detail::Extent(gap) &&
              (axis == GUIAxis::Horizontal || axis == GUIAxis::Vertical),
          "Invalid GUI layout");
  if (tracks.empty()) {
    return {};
  }
  for (const auto &track : tracks) {
    Require(detail::Valid(track.intrinsic) && detail::Valid(track.margin) && detail::Extent(track.value) &&
                detail::Extent(track.minimum) && detail::Extent(track.maximum) &&
                track.minimum <= track.maximum && track.sizing >= GUISizing::Intrinsic &&
                track.sizing <= GUISizing::Flexible &&
                (track.sizing != GUISizing::Flexible || track.value > 0),
            "Invalid GUI track");
  }
  const bool row = axis == GUIAxis::Horizontal;
  const unsigned dim = row ? 0 : 1;
  Rectf area = detail::Inset(bounds, padding.x, padding.y);
  double remaining = (row ? area.width : area.height) - static_cast<double>(gap) * (tracks.size() - 1);
  std::vector<float> lengths;
  std::vector<std::size_t> flexible;
  double weight = 0;
  for (const auto &track : tracks) {
    float size = track.intrinsic[dim];
    if (track.sizing == GUISizing::Fixed) {
      size = track.value;
    }
    if (track.sizing == GUISizing::Flexible) {
      flexible.push_back(lengths.size());
      weight += track.value;
      size = track.minimum;
    }
    lengths.push_back(std::clamp(size, track.minimum, track.maximum));
    remaining -= lengths.back() + 2 * track.margin[dim];
  }
  // Satisfy capped tracks first and distribute excess to uncapped siblings in one pass.
  auto limit = [&](std::size_t i) {
    return static_cast<double>(tracks[i].maximum - tracks[i].minimum) / tracks[i].value;
  };
  std::ranges::sort(flexible, [&](auto a, auto b) { return limit(a) < limit(b); });
  for (auto index : flexible) {
    if (remaining <= 0) {
      break;
    }
    const auto &track = tracks[index];
    const double share = std::min(remaining * track.value / std::max<double>(weight, track.value),
                                  static_cast<double>(track.maximum - track.minimum));
    lengths[index] += static_cast<float>(share);
    remaining -= share;
    weight -= track.value;
  }
  std::vector<Rectf> result;
  result.reserve(tracks.size());
  float position = row ? area.x : area.y;
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    const auto &t = tracks[i];
    const float advance = lengths[i] + 2 * t.margin[dim];
    Rectf cell = row ? Rectf{ position, area.y, advance, area.height }
                     : Rectf{ area.x, position, area.width, advance };
    result.push_back(AnchorGUI(cell, t.intrinsic, row ? GUIAlign::Stretch : t.align,
                               row ? t.align : GUIAlign::Stretch, t.margin));
    position += advance + gap;
  }
  return result;
}

GUIRange VisibleGUIRows(std::size_t count, float height, float offset, float viewport) noexcept {
  if (!(height > 0 && viewport > 0 && offset >= 0 && std::isfinite(height) && std::isfinite(offset) &&
        std::isfinite(viewport))) {
    return {};
  }
  auto index = [count](double v) {
    return v >= static_cast<double>(count) ? count : static_cast<std::size_t>(v);
  };
  return { index(std::floor(static_cast<double>(offset) / height)),
           index(std::ceil((static_cast<double>(offset) + viewport) / height)) };
}

namespace detail {
Rectf GUIState::Remaining() const {
  const auto &group = Current();
  return { group.area.x, group.y, group.area.width,
           std::max(0.f, group.area.height - (group.y - group.area.y)) };
}

Rectf GUIState::Next(const GUIOptions &options, const GUIPalette &style, float height) {
  Check();
  Require(Extent(options.height) && Extent(height), "Invalid GUI item height");
  lastId = 0;
  lastHot = false;
  if (options.bounds) {
    Require(Valid(*options.bounds), "Invalid GUI item bounds");
    return lastBounds = *options.bounds;
  }
  auto &group = groups.back();
  const auto margin = style.margin;
  Rectf rect;
  if (group.columns) {
    const auto column = group.count % group.columns;
    const auto row = group.count / group.columns;
    const float width = std::max(0.f, (group.area.width - (group.columns - 1) * group.gap) / group.columns);
    rect = { group.area.x + column * (width + group.gap), group.area.y + row * (group.rowHeight + group.gap),
             width, group.rowHeight };
    group.y = rect.y + rect.height + group.gap;
    ++group.count;
  } else {
    rect = { group.area.x, group.y, group.area.width,
             (options.height > 0 ? options.height : height) + 2 * margin.y };
    group.y += rect.height + style.gap;
  }
  return lastBounds = Inset(rect, margin.x, margin.y);
}

void GUIState::Push(GUIId id, Rectf area, Size2f padding, std::optional<unsigned> layer, bool overlay) {
  const auto &parent = Current();
  Require(groups.size() < 128 && Valid(area) && Valid(padding), "Invalid GUI group");
  auto content = Inset(area, padding.x, padding.y);
  Group child{ content, Clip(overlay ? root : parent.clip, area), content.y, layer.value_or(parent.layer),
               parent.popup };
  child.opacity = parent.opacity;
  child.scopeDepth = scopes.size();
  child.styleDepth = styles.size();
  groups.push_back(child);
  scopes.push_back(id);
}
void GUIState::Pop(bool popup) {
  auto group = Current();
  if (groups.size() <= 1 || group.popupScope != popup || scopes.size() != group.scopeDepth + 1 ||
      styles.size() != group.styleDepth) {
    throw std::logic_error("Unbalanced GUI group, ID or style");
  }
  groups.pop_back();
  scopes.pop_back();
  if (group.grid) {
    groups.back().y = group.y;
  }
}
} // namespace detail

Rectf GUIContext::Available() const {
  return state->Remaining();
}
Rectf GUIContext::LastBounds() const {
  state->Check();
  return state->lastBounds;
}
GUIId GUIContext::LastId() const {
  state->Check();
  return state->lastId;
}
Rectf GUIContext::Space(float height) {
  state->Check();
  return state->Next({}, state->styles.back(), height);
}
Size2f GUIContext::Measure(std::string_view text, float width) {
  state->Check();
  return state->Layout(text, state->styles.back(), width)->Size();
}
void GUIContext::BeginGroup(std::string_view key, Rectf bounds, Size2f padding) {
  state->Push(Id(key), bounds, padding);
}
void GUIContext::BeginPanel(std::string_view key, Rectf bounds) {
  const auto style = Style();
  state->Push(Id(key), bounds, detail::PanelPadding(style));
  state->Block(bounds);
  state->Surface(bounds, style);
  state->Decorate(GUIRole::Group, key, bounds);
}
void GUIContext::BeginRow(std::string_view key, unsigned columns, float height) {
  BeginGrid(key, columns, height);
}
void GUIContext::BeginGrid(std::string_view key, unsigned columns, float height, float minimumWidth) {
  auto area = Available();
  Require(columns && columns <= 65536 && height > 0 && detail::Extent(height) &&
              detail::Extent(minimumWidth) && !state->groups.back().columns,
          "Invalid grid or nested flow grid");
  const float gap = state->styles.back().gap;
  if (minimumWidth > 0) {
    const float count =
        std::clamp((area.width + gap) / (minimumWidth + gap), 1.f, static_cast<float>(columns));
    columns = static_cast<unsigned>(count);
  }
  BeginGroup(key, area);
  auto &group = state->groups.back();
  group.grid = true;
  group.gap = gap;
  group.columns = columns;
  group.rowHeight = height;
}
void GUIContext::EndGroup() {
  state->Pop(false);
}
} // namespace dune
