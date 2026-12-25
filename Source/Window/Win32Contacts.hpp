#pragma once

#include <algorithm>
#include <cstdint>
#include <variant>
#include <vector>

#include <Dune/Window/Event.hpp>

namespace dune::detail {
// Store both edges so virtual-desktop coordinates cannot overflow a signed extent.
struct Win32TouchSurface {
  int left{}, top{}, right{}, bottom{};

  bool Valid() const noexcept {
    return left < right && top < bottom;
  }

  Point2f Normalize(Point2i pixel) const noexcept {
    const auto fraction = [](double value, double first, double last) {
      return static_cast<float>(std::clamp((value - first) / (last - first), 0., 1.));
    };
    return { fraction(pixel.x, left, right), fraction(pixel.y, top, bottom) };
  }
};

inline EventPen Win32PenSample(Point2i client, float scale, unsigned pressure, int tiltX, int tiltY) {
  const auto tilt = [](int degrees) { return std::clamp(degrees, -90, 90) / 90.f; };
  return { { client.x / scale, client.y / scale },
           std::min(pressure, 1024u) / 1024.f,
           { tilt(tiltX), tilt(tiltY) } };
}

// Each HWND owns its contact sequences. Lost capture can replace the final
// pointer-up message, so retain enough data to finish at the last known point.
class Win32Contacts {
  struct Touch {
    Win32TouchSurface surface;
    Point2f position;
  };
  struct Contact {
    std::uint32_t id;
    std::variant<Touch, EventPen> last;
  };

  std::vector<Contact> active;

  auto Find(std::uint32_t id) {
    return std::ranges::find(active, id, &Contact::id);
  }

  static void Finish(const Contact &contact, const auto &emit) {
    if (const auto *touch = std::get_if<Touch>(&contact.last)) {
      emit(EventTouch{ contact.id, TouchPhase::Cancelled, touch->position });
    } else {
      auto pen = std::get<EventPen>(contact.last);
      pen.pressure = 0;
      emit(pen);
    }
  }

public:
  static constexpr std::size_t MaxContacts = 256;

  void Cancel(std::uint32_t id, const auto &emit) {
    if (auto entry = Find(id); entry != active.end()) {
      Finish(*entry, emit);
      active.erase(entry);
    }
  }

  void CancelAll(const auto &emit) {
    for (const auto &contact : active) {
      Finish(contact, emit);
    }
    active.clear();
  }

  void BeginTouch(std::uint32_t id, Point2i pixel, Win32TouchSurface surface, const auto &emit) {
    Cancel(id, emit);
    if (!surface.Valid() || active.size() >= MaxContacts) {
      return;
    }
    const auto position = surface.Normalize(pixel);
    active.push_back({ id, Touch{ surface, position } });
    emit(EventTouch{ id, TouchPhase::Began, position });
  }

  void UpdateTouch(std::uint32_t id, Point2i pixel, bool ended, const auto &emit) {
    auto entry = Find(id);
    if (entry == active.end()) {
      return;
    }
    if (auto *touch = std::get_if<Touch>(&entry->last)) {
      touch->position = touch->surface.Normalize(pixel);
      emit(EventTouch{ id, ended ? TouchPhase::Ended : TouchPhase::Moved, touch->position });
      if (ended) {
        active.erase(entry);
      }
    }
  }

  void Pen(std::uint32_t id, TouchPhase phase, EventPen sample, const auto &emit) {
    if (phase == TouchPhase::Began) {
      Cancel(id, emit);
      if (active.size() >= MaxContacts) {
        return;
      }
      active.push_back({ id, sample });
    } else {
      auto entry = Find(id);
      if (entry == active.end() || !std::holds_alternative<EventPen>(entry->last)) {
        return;
      }
      if (phase == TouchPhase::Moved) {
        entry->last = sample;
      } else {
        sample.pressure = 0;
        active.erase(entry);
      }
    }
    emit(sample);
  }
};
} // namespace dune::detail
