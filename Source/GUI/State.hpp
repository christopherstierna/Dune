#pragma once

#include "../Core/Utf8.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#include <Dune/GUI.hpp>

namespace dune::detail {
constexpr unsigned PopupLayer = 1024;
constexpr unsigned PreviewLayer = 2048;
constexpr std::size_t TextLimit = 1u << 20;

inline bool Extent(float value) {
  return value >= 0 && value <= 1e7f;
}
inline bool Valid(Size2f size) {
  return Extent(size.x) && Extent(size.y);
}
inline bool Valid(Rectf rect) {
  return Extent(std::abs(rect.x)) && Extent(std::abs(rect.y)) && Extent(rect.width) && Extent(rect.height);
}
inline void Require(bool condition, const char *reason) {
  if (!condition) {
    throw std::invalid_argument(reason);
  }
}
inline Rectf Inset(Rectf rect, float x, float y) {
  return { rect.x + x, rect.y + y, std::max(0.f, rect.width - 2 * x), std::max(0.f, rect.height - 2 * y) };
}
inline Rectf Clip(Rectf a, Rectf b) {
  return Intersection(a, b).value_or(Rectf{});
}
inline Rectf Fit(Rectf rect, Rectf root) {
  rect.width = std::min(rect.width, root.width);
  rect.height = std::min(rect.height, root.height);
  rect.x = std::clamp(rect.x, root.x, root.x + (root.width - rect.width));
  rect.y = std::clamp(rect.y, root.y, root.y + (root.height - rect.height));
  return rect;
}
inline Point2f Center(Rectf r) {
  return { r.x + r.width * .5f, r.y + r.height * .5f };
}
inline Color Alpha(Color c, float fraction) {
  c.a = static_cast<std::uint8_t>(std::round(c.a * std::clamp(fraction, 0.f, 1.f)));
  return c;
}
inline float LineHeight(const GUIPalette &p) {
  return std::ceil(p.fontSize * 1.4f);
}
inline float ControlHeight(const GUIPalette &p) {
  return LineHeight(p) + 2 * p.padding.y;
}
inline float SliderHeight(const GUIPalette &p) {
  return LineHeight(p) + 24;
}
inline Size2f PanelPadding(const GUIPalette &p) {
  return { p.padding.x, p.padding.y * 2 };
}
enum class TabStyle { Standard, Disabled, Dock };
inline float TabHeight(const GUIPalette &p) {
  return std::max(32.f, ControlHeight(p));
}
inline float PixelStroke(float width, float scale) {
  return width > 0 ? std::max(1.f, std::round(width * scale)) / scale : 0.f;
}
// Use the same half-open pixel-center rule as the renderer's GUI scissor.
inline Rectf PixelRect(Rectf r, float scale) {
  auto edge = [scale](float value) {
    return static_cast<float>(std::ceil(static_cast<double>(value) * scale - .5) / scale);
  };
  const float x = edge(r.x), y = edge(r.y);
  return { x, y, edge(r.x + r.width) - x, edge(r.y + r.height) - y };
}
inline Rectf TabBounds(Rectf strip, std::size_t index, std::size_t count) {
  const auto edge = [&](std::size_t i) { return strip.x + strip.width * (static_cast<float>(i) / count); };
  return { edge(index), strip.y, edge(index + 1) - edge(index), strip.height };
}
GUIPalette Override(GUIPalette style, const GUIStyle &overrides);
void ButtonOptions(GUIOptions &options);
Color Legible(Color foreground, Color background, float ratio = 4.5f);
GUIId Hash(GUIId seed, std::string_view key);
GUIId Hash(GUIId seed, GUIId key);

struct Group {
  Rectf area, clip;
  float y{};
  unsigned layer{};
  GUIId popup{};
  unsigned columns{}, count{};
  float rowHeight{}, gap{};
  bool grid{}, popupScope{};
  std::size_t scopeDepth{}, styleDepth{};
  float opacity = 1;
};

// Just enough of the previous submission for z order, navigation and input routing.
// There are no widget objects or references to application data here.
struct Hit {
  GUIId id{};
  Rectf rect{};
  GUIId popup{};
  unsigned layer{};
  GUIRole role{};
  Flags<GUIAction> actions{};
  std::optional<Shortcut> shortcut{};
  bool draggable{}, wheel{};
  GUIId collection{};
  std::size_t row{};
  bool skipTab{};
};
enum class Kind { Press, Move, Release, Wheel, Key, Text, Action, Context };
struct Signal {
  Kind kind{};
  std::size_t index{};
  GUIId target{};
  Point2f point{}, origin{};
  Vector2f delta{};
  EventKey key{};
  GUIAction action{};
  bool claimed{}, captured{}, drag{}, pan{};
  unsigned layer{};
  std::optional<std::size_t> Step(std::size_t index, std::size_t count) const {
    if (kind != Kind::Key || !key.pressed || (key.key != Key::Left && key.key != Key::Right)) {
      return {};
    }
    return (index + (key.key == Key::Left ? count - 1 : 1)) % count;
  }
};
struct Item {
  GUIId id{};
  Rectf rect{}, clip{};
  GUIPalette style;
  bool hovered{}, held{}, focused{}, pressed{}, released{}, activated{}, disabled{}, dragged{};
  int steps{};
  Point2f point{}, origin{};
  Vector2f delta{};
  float hover{}, focus{};
  std::vector<Signal *> events;
  std::size_t element{}, hit{};
  std::optional<std::size_t> TabDestination(std::size_t index, std::size_t count) const {
    std::optional<std::size_t> result;
    for (const auto *event : events) {
      if (auto next = event->Step(index, count)) {
        index = *next;
        result = index;
      }
    }
    return result;
  }
};
inline Rectf Caption(const Item &item) {
  // Keep at least half the width for the caption when a toolbar or grid cell narrows.
  return Inset(item.rect, std::min(item.style.padding.x, item.rect.width * .25f), 0);
}
struct Popup {
  GUIId id{}, restore{};
  Rectf bounds{};
  bool modal{}, submitted{};
  float offset{};
};
struct Transition {
  Clock::time_point start{};
  float from{}, to{};
  bool seen{};
};
struct DropZone {
  GUIId id{}, type{};
  Rectf rect{};
  std::size_t depth{};
  unsigned layer{};
  bool accepts{};
};
struct NodeGesture {
  GUIId canvas{}, node{}, pin{};
  bool panning{}, selecting{};
  std::optional<GUILink> link;
  std::unordered_set<GUIId> selection;
};
struct DockGesture {
  GUIId space{}, panel{};
  Rectf bounds{};
};

struct GUIState {
  GUITheme defaults, theme;
  SystemAppearance system;
  GUIInput input;
  Window *live{};
  std::shared_ptr<GUITextEngine> liveText;
  bool active{}, initialized{}, redraw{}, submittedFocus{}, focusedWindow = true;
  GUIId focus{}, capture{}, lastId{}, hover{}, editor{}, dragSource{}, dragCandidate{};
  Point2f pointer{ -1, -1 }, origin{}, dropPoint{};
  std::optional<std::uintptr_t> touch;
  bool moved{}, lastHot{}, dragActive{}, dragReleased{}, dragSubmitted{}, swallowRelease{};
  bool pointerBlocked{};
  unsigned pointerLayer{}, floatingLayer{};
  Rectf root{}, lastBounds{};
  std::vector<GUIId> scopes;
  std::vector<Group> groups;
  std::vector<GUIPalette> styles;
  std::deque<std::string> textRuns;
  std::vector<GUIDraw> draws;
  std::vector<GUIElement> elements;
  std::vector<std::uint8_t> consumed;
  std::vector<Signal> events;
  std::vector<Hit> previous, hits;
  std::vector<std::pair<GUIId, GUIAction>> actions;
  std::unordered_set<GUIId> seen;
  std::unordered_map<GUIId, Transition> transitions;
  std::vector<Popup> popups;
  std::optional<Rectf> candidate;
  std::optional<Error> error;
  TextInput textInput;
  Point2f textScroll{};
  bool upstream{}, scrollByWheel{};
  GUIDrag drag;
  std::optional<DropZone> target;
  bool spacePressed{}, middlePressed{};
  GUIId pendingCanvas{}, pendingPin{};
  NodeGesture node;
  DockGesture dock;

  void Check() const;
  const Group &Current() const {
    Check();
    return groups.back();
  }
  GUIId Id(std::string_view key) const;
  void Begin(GUIInput frame, const GUITheme *overrideTheme);
  void Route();
  void CancelPointer();
  void SetFocus(GUIId id);
  void Dismiss();
  GUIId Top() const {
    return popups.empty() ? 0 : popups.back().id;
  }
  void Consume(Signal &event);
  void ErrorOnce(const Error &failure) {
    if (!error) {
      error = failure;
    }
  }
  std::optional<GUIDrop> FinishDrag();
  float Animate(GUIId id, bool on, GUITransition transition);
  void Push(GUIId id, Rectf area, Size2f padding = {}, std::optional<unsigned> layer = {},
            bool overlay = false);
  void Pop(bool popup);
  Rectf Next(const GUIOptions &options, const GUIPalette &style, float height);
  Rectf Remaining() const;
  Item Interact(std::string_view label, GUIRole role, const GUIOptions &options = {},
                Flags<GUIAction> actions = Flags{ GUIAction::Focus } | GUIAction::Activate, float height = 0,
                GUIId strip = 0);
  void Describe(const Item &item, std::string_view value, bool selected = false, bool expanded = false);
  void Decorate(GUIRole role, std::string_view label, Rectf bounds, std::string_view value = {});
  void Block(Rectf bounds);
  void Paint(const Item &item, bool selected = false);
  Color ButtonFace(const Item &item, GUIButtonStyle variant, bool selected, Rectf group = {},
                   bool afterSelection = false);
  void ButtonCaption(const Item &item, std::string_view label, Color ink, GUIButtonStyle variant);
  void Control(const Item &item, Color fill, Color border);
  void TabStrip(Rectf bounds, const GUIPalette &p, std::size_t first, std::size_t selected, TabStyle style);
  bool Toggle(std::string_view label, bool &value, GUIRole role, const GUIOptions &options);
  void Add(GUIDraw draw);
  void Box(Rectf bounds, Color color, float radius = 0);
  void Oval(Rectf bounds, Color color);
  void Line(Point2f a, Point2f b, float width, Color color);
  void Border(Rectf rect, Color color, float thickness = 1);
  void FrameBox(Rectf rect, Color fill, Color edge, float radius, float width,
                std::optional<Rectf> clip = {});
  void Surface(Rectf rect, const GUIPalette &style);
  std::shared_ptr<const GUITextLayout> Layout(std::string_view text, const GUIPalette &style,
                                              float width = 0);
  void Text(std::string_view text, Rectf rect, const GUIPalette &style, Color color,
            GUIAlign align = GUIAlign::Start, bool wrap = false, bool underline = false);
  void Run(std::string_view text, Point2f position, Rectf clip, const GUIPalette &style, Color color,
           float width = 0);
  Rectf Scroll(GUIId id, Rectf bounds, float height, float &offset);
};
} // namespace dune::detail
