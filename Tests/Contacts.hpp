#pragma once

#include "../Source/Window/LinuxContacts.hpp"
#include "../Source/Window/Win32Contacts.hpp"
#include "Check.hpp"

#include <limits>
#include <vector>

inline void TestLinuxContacts() {
  using namespace dune;
  struct Surface {
    Size2u size;
    std::vector<EventTouch> events;

    Size2u Size() const {
      return size;
    }
    void Emit(EventTouch event) {
      events.push_back(event);
    }
  };
  using Contacts = detail::LinuxContacts<Surface>;
  Surface first{ { 100, 50 }, {} }, second{ { 50, 100 }, {} };
  Contacts contacts;
  contacts.Begin(nullptr, 1, {});
  contacts.Update(1, {}, true);
  contacts.Begin(&first, 0, { 25, 25 });
  contacts.Begin(&second, 4, { 100, -1 });
  first.size = { 200, 200 };
  contacts.Update(0, Point2f{ 50, 50 }, false);
  CHECK(first.events.empty() && second.events.empty());
  contacts.Frame();
  CHECK(first.events.size() == 2 && second.events.size() == 1);
  CHECK(first.events[0].phase == TouchPhase::Began && first.events[0].contact == 0);
  CHECK(first.events[0].position == Point2f{ .25f, .5f });
  CHECK(first.events[1].phase == TouchPhase::Moved && first.events[1].position == Point2f{ .5f, 1 });
  CHECK(second.events[0].position == Point2f{ 1, 0 });
  contacts.Update(0, {}, true);
  contacts.Update(0, {}, true);
  contacts.Update(4, Point2f{ 25, 25 }, false);
  contacts.CancelAll();
  contacts.CancelAll();
  CHECK(first.events.size() == 3 && first.events.back().phase == TouchPhase::Ended);
  CHECK(first.events.back().position == first.events[1].position);
  CHECK(second.events.size() == 3 && second.events.back().phase == TouchPhase::Cancelled);
  CHECK(second.events.back().position == Point2f{ .5f, .25f });

  // Reuse a seat ID on a different surface, then destroy a peer mid-frame.
  contacts.Begin(&first, 4, {});
  contacts.Begin(&second, 4, {});
  contacts.Begin(&second, 5, {});
  contacts.Forget(&second);
  contacts.Update(4, {}, true);
  contacts.CancelAll();
  CHECK(first.events.size() == 5 && first.events.back().phase == TouchPhase::Cancelled);
  CHECK(second.events.size() == 3);

  // XInput2 supplies a final position. Independent windows can reuse IDs.
  Contacts other;
  contacts.Begin(&first, 7, {});
  other.Begin(&second, 7, {});
  contacts.Update(7, Point2f{ 150, 100 }, true);
  other.CancelAll();
  contacts.Frame();
  CHECK(first.events.back().phase == TouchPhase::Ended &&
        first.events.back().position == Point2f{ .75f, .5f });
  CHECK(second.events.back().phase == TouchPhase::Cancelled);

  first.events.clear();
  first.size = {};
  contacts.Begin(&first, 1, {});
  first.size = { 1, 1 };
  contacts.Begin(&first, 2, { std::numeric_limits<float>::quiet_NaN(), 0 });
  contacts.Frame();
  CHECK(first.events.empty());
  for (unsigned i = 0; i <= Contacts::MaxContacts; ++i) {
    contacts.Begin(&first, i, {});
  }
  contacts.CancelAll();
  CHECK(first.events.size() == 2 * Contacts::MaxContacts);
  contacts.Begin(&first, 0, {});
  for (unsigned i = 1; i < Contacts::MaxFrameSamples; ++i) {
    contacts.Update(0, Point2f{}, false);
  }
  try {
    contacts.Update(0, Point2f{}, false);
    CHECK(false);
  } catch (const std::length_error &) {
  }
  contacts.Forget(&first);
  contacts.Frame();
  CHECK(first.events.size() == 2 * Contacts::MaxContacts);
}

inline void TestContacts() {
  using namespace dune;
  using detail::Win32Contacts;
  using detail::Win32TouchSurface;

  constexpr Win32TouchSurface secondary{ -1920, -240, 0, 840 };
  CHECK(secondary.Normalize({ -960, 30 }) == Point2f{ .5f, .25f });
  CHECK(secondary.Normalize({ 80, -400 }) == Point2f{ 1, 0 });
  constexpr auto low = std::numeric_limits<int>::min();
  constexpr auto high = std::numeric_limits<int>::max();
  CHECK(Win32TouchSurface{ low, low, high, high }.Normalize({ 0, 0 }) == Point2f{ .5f, .5f });

  Win32Contacts first, second;
  std::vector<Event> events;
  const auto emit = [&](auto sample) { events.emplace_back(1, sample); };
  const auto other = [&](auto sample) { events.emplace_back(2, sample); };
  const auto touch = [&](unsigned index) {
    const auto *event = events.at(index).GetIf<EventTouch>();
    CHECK(event);
    return *event;
  };

  first.BeginTouch(1, {}, {}, emit);
  first.UpdateTouch(1, {}, false, emit);
  first.Cancel(1, emit);
  CHECK(events.empty());
  first.BeginTouch(7, { -1920, -240 }, secondary, emit);
  first.BeginTouch(8, { -960, 300 }, secondary, emit);
  first.UpdateTouch(7, { -1440, 30 }, false, emit);
  first.UpdateTouch(8, { 10, 850 }, true, emit);
  first.Cancel(8, emit);
  second.BeginTouch(7, { -480, 300 }, secondary, other);
  first.CancelAll(emit);
  first.CancelAll(emit);
  first.UpdateTouch(7, {}, true, emit);
  second.UpdateTouch(7, { -960, 300 }, true, other);
  CHECK(events.size() == 7);
  CHECK(touch(0).phase == TouchPhase::Began && touch(0).contact == 7 && touch(0).position == Point2f{});
  CHECK(touch(1).phase == TouchPhase::Began && touch(1).contact == 8);
  CHECK(touch(2).phase == TouchPhase::Moved && touch(2).position == Point2f{ .25f, .25f });
  CHECK(touch(3).phase == TouchPhase::Ended && touch(3).position == Point2f{ 1, 1 });
  CHECK(touch(5).phase == TouchPhase::Cancelled && touch(5).position == touch(2).position);
  CHECK(events[5].Window() == 1 && events[6].Window() == 2 && touch(6).phase == TouchPhase::Ended);

  events.clear();
  const auto pen = detail::Win32PenSample({ -20, 200 }, 1.25f, 512, -45, 90);
  CHECK(pen.position == Point2f{ -16, 160 } && pen.tilt == Vector2f{ -.5f, 1 } && pen.pressure == .5f);
  const auto full = detail::Win32PenSample({ 30, 60 }, 1.5f, 2048, 120, -180);
  CHECK(full.pressure == 1 && full.tilt == Vector2f{ 1, -1 });
  first.Pen(1, TouchPhase::Moved, pen, emit);
  first.Pen(1, TouchPhase::Began, pen, emit);
  first.Pen(1, TouchPhase::Moved, full, emit);
  first.Cancel(1, emit);
  first.Pen(1, TouchPhase::Ended, pen, emit);
  CHECK(events.size() == 3 && events.back().IsType<EventPen>());
  const auto *release = events.back().GetIf<EventPen>();
  CHECK(release->pressure == 0 && release->position == full.position && release->tilt == full.tilt);

  // A reused pointer ID cannot leave the original contact active.
  events.clear();
  first.BeginTouch(1, {}, secondary, emit);
  first.Pen(1, TouchPhase::Began, full, emit);
  first.Pen(1, TouchPhase::Ended, pen, emit);
  first.CancelAll(emit);
  CHECK(events.size() == 4 && touch(1).phase == TouchPhase::Cancelled);
  CHECK(events.back().IsType<EventPen>() && events.back().GetIf<EventPen>()->pressure == 0);

  events.clear();
  for (unsigned i = 0; i <= Win32Contacts::MaxContacts; ++i) {
    first.BeginTouch(i, {}, secondary, emit);
  }
  CHECK(events.size() == Win32Contacts::MaxContacts);
  first.CancelAll(emit);
  CHECK(events.size() == 2 * Win32Contacts::MaxContacts);
}
