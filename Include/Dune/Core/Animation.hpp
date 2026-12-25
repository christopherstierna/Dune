#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

#include <Dune/Core/Interpolation.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Time relative to the beginning of an animation, expressed in seconds.
using AnimationTime = std::chrono::duration<double>;

/// Immutable two-endpoint interpolation, sampled using an external clock.
template <class T> class Tween {
public:
  /// Own both values. Throws std::invalid_argument unless duration is positive and finite.
  Tween(T from, T to, AnimationTime duration, Easing easing = Easing::Linear)
      : from(std::move(from)), to(std::move(to)), duration(duration), easing(easing) {
    if (!std::isfinite(duration.count()) || duration.count() <= 0) {
      throw std::invalid_argument("Tween duration must be positive and finite");
    }
  }

  /// Clamp to the start or end value outside the duration. NaN is invalid.
  [[nodiscard]] T Sample(AnimationTime elapsed) const {
    if (std::isnan(elapsed.count())) {
      throw std::invalid_argument("Invalid tween time");
    }
    return Lerp(from, to, Ease(easing, elapsed / duration));
  }

private:
  T from;
  T to;
  AnimationTime duration;
  Easing easing;
};

/// One animation value and the easing for the interval that follows it.
template <class T> struct Keyframe {
  AnimationTime time;              ///< Offset from the start of the animation.
  T value;                         ///< Value reached at this time.
  Easing easing{ Easing::Linear }; ///< Ignored on the last keyframe.
};

/// Owned, single-track playback cursor. A looping timeline covers [0,duration).
/// Instances are independent. Synchronize concurrent mutation of the same instance.
template <class T> class Timeline {
public:
  /// Require at least two finite, strictly increasing times starting at zero.
  /// @throws std::invalid_argument if those requirements are violated.
  explicit Timeline(std::vector<Keyframe<T>> frames, bool loop = false)
      : frames(std::move(frames)), loop(loop) {
    if (this->frames.size() < 2 || this->frames.front().time != AnimationTime::zero()) {
      throw std::invalid_argument("Timeline requires at least two keys starting at zero");
    }
    for (std::size_t i = 1; i < this->frames.size(); ++i) {
      const auto time = this->frames[i].time;
      if (!std::isfinite(time.count()) || time <= this->frames[i - 1].time) {
        throw std::invalid_argument("Keyframe times must be finite and strictly increasing");
      }
    }
  }

  /// Current playhead relative to the first keyframe.
  [[nodiscard]] AnimationTime Position() const noexcept {
    return position;
  }

  /// Time spanned by one pass, zero on an empty moved-from track.
  [[nodiscard]] AnimationTime Duration() const noexcept {
    return frames.empty() ? AnimationTime::zero() : frames.back().time;
  }

  /// Non-looping tracks finish on their final keyframe.
  [[nodiscard]] bool Finished() const noexcept {
    return !loop && position == Duration();
  }

  /// Clamp a non-looping cursor or wrap a looping one, including negative offsets.
  /// @throws std::invalid_argument for a non-finite time.
  void Seek(AnimationTime time) {
    if (!std::isfinite(time.count())) {
      throw std::invalid_argument("Invalid timeline time");
    }

    if (!loop || frames.empty()) {
      position = std::clamp(time, AnimationTime::zero(), Duration());
      return;
    }

    const double duration = Duration().count();
    double wrapped = std::fmod(time.count(), duration);
    if (wrapped < 0) {
      wrapped += duration;
    }
    position = AnimationTime{ wrapped == duration ? 0 : wrapped };
  }

  /// Move the playhead by a signed duration. The resulting time must be finite.
  void Advance(AnimationTime delta) {
    Seek(position + delta);
  }

  /// Sample the current interval. O(log N) search with no internal allocations.
  /// @throws std::logic_error on an empty moved-from track.
  [[nodiscard]] T Value() const {
    if (frames.empty()) {
      throw std::logic_error("Cannot sample a moved-from timeline");
    }

    const auto next = std::upper_bound(frames.begin(), frames.end(), position,
                                       [](AnimationTime at, const auto &key) { return at < key.time; });
    if (next == frames.end()) {
      return frames.back().value;
    }

    const auto &prior = *(next - 1);
    const double progress = (position - prior.time) / (next->time - prior.time);
    return Lerp(prior.value, next->value, Ease(prior.easing, progress));
  }

private:
  std::vector<Keyframe<T>> frames;
  bool loop;
  AnimationTime position{};
};
/// @}
} // namespace dune
