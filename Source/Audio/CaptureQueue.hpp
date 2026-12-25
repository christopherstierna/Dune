#pragma once

#include <algorithm>
#include <atomic>

#include <Dune/Audio/Input.hpp>

namespace dune::detail {
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

inline Clock::duration FrameTime(std::size_t frames, unsigned rate) noexcept {
  return std::chrono::duration_cast<Clock::duration>(Seconds{ static_cast<double>(frames) / rate });
}

// One callback producer and one control-thread consumer. Only the first slot of
// each block needs a descriptor. The consumer copies it before releasing any slot,
// so a partial read can free space immediately without losing its timestamp.
class CaptureQueue {
public:
  explicit CaptureQueue(const AudioInputConfig &config)
      : channels(config.channels), rate(config.sampleRate), capacity(config.queueFrames),
        samples(capacity * channels), blocks(capacity) {}

  void Publish(std::span<const float> input, Clock::time_point first, bool estimated, bool reset = false,
               std::uint64_t skipped = 0) noexcept {
    const auto frames = input.size() / channels;
    if (!frames || input.size() % channels || Failed()) {
      return;
    }
    sequence += skipped;
    const auto start = written.load(std::memory_order_relaxed);
    const auto used = static_cast<std::size_t>(start - read.load(std::memory_order_acquire));
    const auto count = std::min(frames, capacity - used);
    if (count) {
      const auto offset = static_cast<std::size_t>(start) & (capacity - 1);
      const auto prefix = std::min(count, capacity - offset) * channels;
      std::copy_n(input.data(), prefix, samples.data() + offset * channels);
      std::copy_n(input.data() + prefix, count * channels - prefix, samples.data());
      blocks[offset] = { count,
                         { first, sequence, estimated, gap || reset || skipped || first < lastStart } };
      lastStart = first;
      written.store(start + count, std::memory_order_release);
    }
    gap = count < frames;
    if (gap) {
      overruns.fetch_add(frames - count, std::memory_order_relaxed);
    }
    sequence += frames;
  }

  [[nodiscard]] std::size_t Available() const noexcept {
    return static_cast<std::size_t>(written.load(std::memory_order_acquire) -
                                    read.load(std::memory_order_relaxed));
  }
  [[nodiscard]] std::uint64_t OverrunFrames() const noexcept {
    return overruns.load(std::memory_order_relaxed);
  }
  void Fail() noexcept {
    failed.store(true, std::memory_order_release);
  }
  [[nodiscard]] bool Failed() const noexcept {
    return failed.load(std::memory_order_acquire);
  }

  std::expected<AudioInputBlock, Error> Read(std::span<float> output) {
    if (output.size() % channels) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Audio input requires whole frames" });
    }
    // A final failure is published after all valid frames. Drain these before
    // signalling loss, even if the native stream has stopped completely.
    const bool lost = Failed();
    if (Available() == 0) {
      if (lost) {
        return std::unexpected(Error{ ErrorCode::DeviceLost, "Audio input disconnected or stopped" });
      }
      return AudioInputBlock{};
    }
    if (output.empty()) {
      return AudioInputBlock{};
    }
    const auto start = read.load(std::memory_order_relaxed);
    const auto offset = static_cast<std::size_t>(start) & (capacity - 1);
    if (consumed == active.frames) {
      active = blocks[offset];
      consumed = 0;
    }
    const auto count = std::min(active.frames - consumed, output.size() / channels);
    const auto prefix = std::min(count, capacity - offset) * channels;
    std::copy_n(samples.data() + offset * channels, prefix, output.data());
    std::copy_n(samples.data(), count * channels - prefix, output.data() + prefix);
    auto stamp = active.stamp;
    if (consumed) {
      stamp.time += FrameTime(consumed, rate);
      stamp.sequence += consumed;
      stamp.discontinuity = false;
    }
    consumed += count;
    read.store(start + count, std::memory_order_release);
    return AudioInputBlock{ count, stamp };
  }

private:
  const unsigned channels;
  const unsigned rate;
  const std::size_t capacity;
  std::vector<float> samples;
  std::vector<AudioInputBlock> blocks;
  std::atomic<std::uint64_t> written{}, read{}, overruns{};
  std::atomic<bool> failed{};
  // Producer only.
  std::uint64_t sequence{};
  Clock::time_point lastStart{};
  bool gap{ true };
  // Consumer only.
  AudioInputBlock active{};
  std::size_t consumed{};
};
} // namespace dune::detail
