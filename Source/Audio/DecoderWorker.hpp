#pragma once

#include <atomic>
#include <optional>
#include <thread>
#include <vector>

#include <Dune/Audio/Import.hpp>

namespace dune::audio_detail {
// Single producer/consumer mailbox. Only the worker touches AudioStream.
// A published block remains immutable until the control thread submits again.
class DecoderWorker {
public:
  struct Block {
    std::span<const StereoFrame> samples;
    std::uint64_t next{};
    bool eof{};
    std::optional<Error> error;
  };

  DecoderWorker(AudioStream &input, std::size_t capacity);
  ~DecoderWorker();
  DecoderWorker(const DecoderWorker &) = delete;
  DecoderWorker &operator=(const DecoderWorker &) = delete;

  // Cancellation is also safe in Advance. No wakeup or wait in the render path.
  void Invalidate() noexcept;
  [[nodiscard]] bool Busy() const noexcept;
  [[nodiscard]] const Block *Published() const noexcept;
  // Only after Busy() has returned false. Request ends at the loop boundary.
  void Request(std::uint64_t position, std::uint64_t end, bool looping, bool reposition) noexcept;

private:
  enum class State { Idle, Requested, Ready, Stopping };
  void Run() noexcept;
  std::expected<void, Error> Decode();
  bool Cancelled() const noexcept;

  AudioStream &input;
  std::vector<StereoFrame> samples;
  Block block;
  std::atomic<State> state{ State::Idle };
  std::atomic<std::uint64_t> generation{};
  std::uint64_t submitted{};
  std::uint64_t position{};
  std::uint64_t end{};
  bool looping{};
  bool reposition{};
  std::thread thread;
};
} // namespace dune::audio_detail
