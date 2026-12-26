#pragma once

#include "Check.hpp"

#include <algorithm>
#include <cmath>

#include <Dune/GUI.hpp>

namespace replay {
using namespace dune;
constexpr WindowId WindowKey = 7;
inline Event Press(float x, float y) {
  return { WindowKey, EventMouseButton{ MouseButton::Left, true, { x, y } } };
}
inline Event Release(float x, float y) {
  return { WindowKey, EventMouseButton{ MouseButton::Left, false, { x, y } } };
}
inline Event Move(float x, float y) {
  return { WindowKey, EventMouseMoved{ { x, y }, {} } };
}
inline Event Down(Key key, Flags<Modifier> mods = {}) {
  return { WindowKey, EventKey{ .modifiers = mods, .pressed = true, .key = key } };
}
inline Event Text(std::string text) {
  return { WindowKey, EventText{ std::move(text) } };
}
inline Event Preview(std::string text) {
  return { WindowKey, EventComposition{ std::move(text) } };
}
inline GUIInput Frame(std::span<const Event> events = {}, int time = 0, Size2f size = { 640, 480 }) {
  return { .size = size,
           .window = WindowKey,
           .events = events,
           .time = Clock::time_point{} + std::chrono::milliseconds(time) };
}
inline const GUIElement &Find(const GUIFrame &frame, std::string_view name) {
  auto it = std::ranges::find(frame.elements, name, &GUIElement::name);
  CHECK(it != frame.elements.end());
  return *it;
}
inline bool Near(float a, float b) {
  return std::abs(a - b) < .001f;
}
template <typename F> void Invalid(F check) {
  try {
    check();
    CHECK(false);
  } catch (const std::invalid_argument &) {
  }
}
} // namespace replay
