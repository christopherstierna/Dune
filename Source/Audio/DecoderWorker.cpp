#include "DecoderWorker.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace dune::audio_detail {
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

DecoderWorker::DecoderWorker(AudioStream &input, std::size_t capacity)
    : input(input), samples(capacity), thread([this] { Run(); }) {}

DecoderWorker::~DecoderWorker() {
  state.store(State::Stopping, std::memory_order_release);
  state.notify_one();
  thread.join();
}

void DecoderWorker::Invalidate() noexcept {
  generation.fetch_add(1, std::memory_order_relaxed);
}

bool DecoderWorker::Busy() const noexcept {
  return state.load(std::memory_order_acquire) == State::Requested;
}

const DecoderWorker::Block *DecoderWorker::Published() const noexcept {
  if (state.load(std::memory_order_acquire) != State::Ready || Cancelled()) {
    return nullptr;
  }
  return &block;
}

void DecoderWorker::Request(std::uint64_t start, std::uint64_t stop, bool wrap, bool seek) noexcept {
  submitted = generation.load(std::memory_order_relaxed);
  position = start;
  end = stop;
  looping = wrap;
  reposition = seek;
  state.store(State::Requested, std::memory_order_release);
  state.notify_one();
}

bool DecoderWorker::Cancelled() const noexcept {
  return generation.load(std::memory_order_relaxed) != submitted ||
         state.load(std::memory_order_acquire) == State::Stopping;
}

void DecoderWorker::Run() noexcept {
  for (;;) {
    auto current = state.load(std::memory_order_acquire);
    if (current == State::Stopping) {
      return;
    }
    if (current != State::Requested) {
      state.wait(current, std::memory_order_acquire);
      continue;
    }
    block = {};
    try {
      if (auto result = Decode(); !result) {
        block.error = std::move(result.error());
      }
    } catch (...) {
      // Avoid further allocation if a decoder failed to allocate.
      block.error.emplace(ErrorCode::Platform, std::string{});
    }
    // Never overwrite Stopping if destruction raced with the last read.
    if (!state.compare_exchange_strong(current, State::Ready, std::memory_order_release,
                                       std::memory_order_relaxed)) {
      return;
    }
  }
}

std::expected<void, Error> DecoderWorker::Decode() {
  if (Cancelled()) {
    return {};
  }
  if (position != input.Position() && (reposition || looping || position < input.Position())) {
    if (auto result = input.Seek(position); !result) {
      return result;
    }
  }
  // For a large playback step past a compressed queue, skip sequentially
  // until the target or EOF. A decoder's reported length may include padding.
  while (input.Position() < position && !Cancelled()) {
    std::array<StereoFrame, 1024> scratch;
    const auto count = std::min<std::uint64_t>(position - input.Position(), scratch.size());
    const auto read = input.Read(std::span{ scratch }.first(count));
    if (!read) {
      return std::unexpected(read.error());
    }
    if (*read < count) {
      block.eof = true;
      block.next = input.Position();
      return {};
    }
  }

  const auto wanted = std::min<std::uint64_t>(samples.size(), end - position);
  std::size_t written{};
  while (written < wanted && !Cancelled()) {
    const auto count = std::min<std::size_t>(1024, wanted - written);
    auto read = input.Read(std::span{ samples }.subspan(written, count));
    if (!read) {
      return std::unexpected(read.error());
    }
    written += *read;
    if (*read < count) {
      if (looping || (reposition && !written)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Audio ended before the requested region" });
      }
      break;
    }
  }
  block.samples = std::span{ samples }.first(written);
  block.next = input.Position();
  block.eof = !looping && (written < wanted || block.next == end);
  return {};
}
} // namespace dune::audio_detail
