#pragma once

#include "Utf8.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include <Dune/Window/Event.hpp>

namespace dune::detail {
// XIM indices count characters, not UTF-8 bytes. Reject broken deltas without
// splicing a partial character or growing an unbounded composition buffer.
class Preedit {
public:
  static constexpr std::size_t MaxBytes = 65535;

  bool Replace(int first, int count, std::string_view replacement) {
    if (first < 0 || count < 0 || replacement.size() > MaxBytes || !ValidText(replacement)) {
      return false;
    }
    const auto begin = Advance(0, first);
    const auto end = Advance(begin, count);
    if (end > text.size() || text.size() - (end - begin) > MaxBytes - replacement.size()) {
      return false;
    }
    text.replace(begin, end - begin, replacement);
    return true;
  }

  const std::string &Text() const noexcept {
    return text;
  }

  void Clear() noexcept {
    text.clear();
  }

private:
  std::size_t Advance(std::size_t start, int count) const noexcept {
    while (count-- > 0) {
      if (start >= text.size()) {
        return std::string::npos;
      }
      ++start;
      while (start < text.size() && (text[start] & 0xc0) == 0x80) {
        ++start;
      }
    }
    return start;
  }

  std::string text;
};

// A Wayland done event atomically ends the previous composition, commits
// text once, then publishes the next composition. A leave discards the batch.
class TextTransaction {
public:
  void StagePreedit(const char *text) {
    pending = Checked(text);
  }

  void StageCommit(const char *text) {
    committed = Checked(text);
  }

  template <class Peer> void Done(Peer &window) {
    if (!committed.empty()) {
      Clear(window);
      window.Emit(EventText{ std::exchange(committed, {}) });
    }
    if (current != pending) {
      current = std::move(pending);
      window.Emit(EventComposition{ current });
    }
    pending.clear();
  }

  template <class Peer> void Clear(Peer &window) {
    if (!current.empty()) {
      current.clear();
      window.Emit(EventComposition{});
    }
  }

  bool Composing() const noexcept {
    return !current.empty() || !pending.empty();
  }

private:
  static std::string Checked(const char *text) {
    const std::string_view value = text ? text : "";
    if (value.size() > 4000 || !ValidText(value)) {
      throw std::runtime_error("Invalid Wayland text input");
    }
    return std::string(value);
  }

  std::string current, committed, pending;
};

struct Activation {
  bool active{};
  template <class Emit> void Update(bool focused, Emit emit) {
    if (focused != active) {
      emit(EventActivation{ focused });
      active = focused;
    }
  }
};

// Fractional-scale-v1 uses 120ths. Round each dimension, ties away from zero.
inline Size2u WaylandPixels(Size2u size, unsigned scale) {
  if (!size.x || !size.y || size.x > 32767 || size.y > 32767 || !scale || scale > 32767 * 120u) {
    throw std::length_error("Unsupported Wayland surface dimensions or scale");
  }
  const auto pixels = [scale](unsigned n) {
    return std::max(1u, static_cast<unsigned>((std::uint64_t{ n } * scale + 60) / 120));
  };
  return { pixels(size.x), pixels(size.y) };
}
} // namespace dune::detail
