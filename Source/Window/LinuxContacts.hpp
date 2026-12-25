#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include <Dune/Window/Event.hpp>

namespace dune::detail {
// A Wayland seat supplies the target surface only on down. Keep the stable
// peer and its initial client extent until up, cancellation or peer teardown.
// XInput2 supplies the target on every sample and uses one tracker per window.
template <class Peer> class LinuxContacts {
  struct Contact {
    Peer *owner;
    std::uint32_t id;
    Size2u extent;
    Point2f position;
  };
  struct Sample {
    Peer *owner;
    EventTouch event;
  };
  std::vector<Contact> active;
  std::vector<Sample> pending;

  auto Find(std::uint32_t id) {
    return std::ranges::find(active, id, &Contact::id);
  }

  static Point2f Normalize(Point2f point, Size2u extent) {
    return { std::clamp(point.x / extent.x, 0.f, 1.f), std::clamp(point.y / extent.y, 0.f, 1.f) };
  }

  void Queue(const Contact &contact, TouchPhase phase) {
    if (pending.size() >= MaxFrameSamples) {
      throw std::length_error("Too many touch samples before the end of a frame");
    }
    pending.push_back({ contact.owner, { contact.id, phase, contact.position } });
  }

public:
  static constexpr std::size_t MaxContacts = 256;
  static constexpr std::size_t MaxFrameSamples = 4096;

  void Begin(Peer *owner, std::uint32_t id, Point2f point) {
    if (auto old = Find(id); old != active.end()) {
      Queue(*old, TouchPhase::Cancelled);
      active.erase(old);
    }
    if (!owner || active.size() >= MaxContacts || !std::isfinite(point.x) || !std::isfinite(point.y)) {
      return;
    }
    const auto size = owner->Size();
    if (!size.x || !size.y) {
      return;
    }
    active.push_back({ owner, id, size, Normalize(point, size) });
    Queue(active.back(), TouchPhase::Began);
  }

  void Update(std::uint32_t id, std::optional<Point2f> point, bool ended) {
    auto entry = Find(id);
    if (entry == active.end()) {
      return;
    }
    // Wayland up has no position. Retain the last valid sample.
    if (point && std::isfinite(point->x) && std::isfinite(point->y)) {
      entry->position = Normalize(*point, entry->extent);
    }
    Queue(*entry, ended ? TouchPhase::Ended : TouchPhase::Moved);
    if (ended) {
      active.erase(entry);
    }
  }

  void Frame() {
    for (const auto &sample : pending) {
      sample.owner->Emit(sample.event);
    }
    pending.clear();
  }

  void CancelAll() {
    // A compositor may cancel without sending a final frame.
    Frame();
    for (const auto &contact : active) {
      contact.owner->Emit(EventTouch{ contact.id, TouchPhase::Cancelled, contact.position });
    }
    active.clear();
  }

  void Forget(Peer *owner) noexcept {
    const auto matches = [owner](const auto &item) { return item.owner == owner; };
    std::erase_if(active, matches);
    std::erase_if(pending, matches);
  }
};
} // namespace dune::detail
