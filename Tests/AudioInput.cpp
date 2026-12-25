#include "../Source/Audio/CaptureQueue.hpp"
#include "../Source/Audio/DeviceSelection.hpp"
#include "Check.hpp"

#include <array>
#include <thread>
#include <type_traits>

namespace {
using namespace dune;
using namespace std::chrono_literals;

void Validation() {
  static_assert(!std::is_copy_constructible_v<AudioInput>);
  static_assert(std::is_nothrow_move_constructible_v<AudioInput>);
  static_assert(std::is_nothrow_move_assignable_v<AudioInput>);
  // All failures precede device discovery and permission checks.
  for (const auto &config :
       { AudioInputConfig{ .sampleRate = 7999 }, AudioInputConfig{ .sampleRate = 384001 },
         AudioInputConfig{ .channels = 0 }, AudioInputConfig{ .channels = 3 },
         AudioInputConfig{ .queueFrames = 0 }, AudioInputConfig{ .queueFrames = 9 },
         AudioInputConfig{ .queueFrames = 1u << 21 }, AudioInputConfig{ .device = "" },
         AudioInputConfig{ .device = "mic", .deviceId = "id" },
         AudioInputConfig{ .deviceId = std::string("abc\0def", 7) } }) {
    const auto opened = AudioInput::Open(config);
    CHECK(!opened && opened.error().Code() == ErrorCode::InvalidArgument);
  }
  const auto invalid = AudioOutput::Open({ .device = "output", .deviceId = "other" });
  CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);
}

void Blocks() {
  const AudioInputConfig config{ .sampleRate = 8000, .channels = 2, .queueFrames = 4 };
  detail::CaptureQueue queue(config);
  const auto start = Clock::time_point{ 5s };
  std::array<float, 10> samples{};
  CHECK(queue.Read(samples)->frames == 0);
  constexpr std::array first{ 1.f, -1.f, 2.f, -2.f, 3.f, -3.f };
  constexpr std::array second{ 4.f, -4.f, 5.f, -5.f, 6.f, -6.f, 7.f, -7.f };
  queue.Publish(first, start, false);
  CHECK(queue.Available() == 3 && queue.OverrunFrames() == 0);
  CHECK(queue.Read({})->frames == 0);
  auto invalid = queue.Read(std::span{ samples }.first(5));
  CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument && queue.Available() == 3);
  auto block = queue.Read(std::span{ samples }.first(4));
  CHECK(block && block->frames == 2 && block->stamp.discontinuity && !block->stamp.estimated);
  CHECK(block->stamp.time == start && block->stamp.sequence == 0);
  CHECK(samples[0] == 1 && samples[1] == -1 && samples[2] == 2 && samples[3] == -2 && samples[4] == 0);

  // The next block wraps and overwrites the first descriptor while one frame remains.
  queue.Publish(second, start + 375us, false);
  CHECK(queue.Available() == 4 && queue.OverrunFrames() == 1);
  queue.Publish(first, start + 875us, false);
  CHECK(queue.OverrunFrames() == 4);
  block = queue.Read(samples);
  CHECK(block->frames == 1 && block->stamp.time == start + 250us && block->stamp.sequence == 2);
  CHECK(!block->stamp.discontinuity && samples[0] == 3 && samples[1] == -3);
  queue.Publish(first, start + 1250us, true);
  CHECK(queue.OverrunFrames() == 6);
  block = queue.Read(samples);
  CHECK(block->frames == 3 && block->stamp.sequence == 3 && block->stamp.time == start + 375us);
  CHECK(!block->stamp.discontinuity &&
        std::ranges::equal(std::span{ samples }.first(6), std::span{ second }.first(6)));
  block = queue.Read(samples);
  CHECK(block->frames == 1 && block->stamp.discontinuity && block->stamp.estimated);
  CHECK(block->stamp.sequence == 10 && block->stamp.time == start + 1250us);
  CHECK(queue.Available() == 0);

  queue.Publish(first, start + 2ms, false, true, 3);
  block = queue.Read(samples);
  CHECK(block->frames == 3 && block->stamp.discontinuity && block->stamp.sequence == 16);
  queue.Publish(first, start, false);
  queue.Fail();
  queue.Publish(first, start, false);
  block = queue.Read(samples);
  CHECK(block->frames == 3 && block->stamp.discontinuity);
  block = queue.Read(samples);
  CHECK(!block && block.error().Code() == ErrorCode::DeviceLost);
  detail::CaptureQueue replacement(config);
  replacement.Publish(first, start + 1s, true);
  block = replacement.Read(samples);
  CHECK(block->stamp.discontinuity && block->stamp.sequence == 0 && replacement.OverrunFrames() == 0);
}

void Contention() {
  detail::CaptureQueue queue({ .sampleRate = 48000, .channels = 6, .queueFrames = 256 });
  constexpr unsigned count = 100000;
  constexpr std::size_t batch = 7;
  std::atomic<bool> done{};
  std::thread producer([&] {
    std::array<float, 6 * batch> input{};
    for (unsigned i = 0; i < count; ++i) {
      for (unsigned j = 0; j < input.size(); ++j) {
        input[j] = static_cast<float>(i * input.size() + j);
      }
      queue.Publish(input, Clock::time_point{ detail::FrameTime(i * batch, 48000) }, false);
    }
    done.store(true, std::memory_order_release);
  });
  std::array<float, 18> samples{};
  std::uint64_t frames{}, next{};
  while (!done.load(std::memory_order_acquire) || queue.Available()) {
    const auto block = queue.Read(samples);
    CHECK(block);
    if (!block->frames) {
      std::this_thread::yield();
      continue;
    }
    const auto position = block->stamp.sequence;
    CHECK(position >= next && block->stamp.discontinuity == (!frames || position != next));
    for (unsigned i = 0; i < block->frames * 6; ++i) {
      CHECK(samples[i] == static_cast<float>(position * 6 + i));
    }
    frames += block->frames;
    next = position + block->frames;
  }
  producer.join();
  CHECK(frames && frames + queue.OverrunFrames() == count * batch);
}

void Discovery() {
  using enum AudioDeviceChangeKind;
  const AudioDeviceInfo a{ "Mic", true, "one", { { 48000, 48000, 1 }, { 44100, 44100, 1 } }, 48000 };
  const AudioDeviceInfo b{ "Mic", false, "two" };
  std::vector<AudioDeviceInfo> before{ b, a, a };
  detail::NormalizeDevices(before);
  CHECK(before.size() == 2 && before.front().id == "one");
  std::vector<AudioDeviceChange> changes;
  detail::CompareDevices({}, before, true, changes);
  CHECK(changes.size() == 2 && changes[0].kind == Connected && changes[1].input);
  changes.clear();
  auto after = std::vector{ a, b };
  detail::NormalizeDevices(after);
  detail::CompareDevices(before, after, true, changes);
  CHECK(changes.empty());
  after[0].isDefault = false;
  after[0].sampleRate = 44100;
  after[1].isDefault = true;
  detail::CompareDevices(before, after, true, changes);
  CHECK(changes.size() == 3 && changes[0].kind == DefaultChanged && changes[1].kind == CapabilitiesChanged);
  CHECK(changes[2].kind == DefaultChanged && changes[2].device.isDefault);
  changes.clear();
  after.erase(after.begin());
  after[0].formats.push_back({ 8000, 48000, 2 });
  detail::CompareDevices(before, after, false, changes);
  CHECK(changes[0].kind == Disconnected && changes[0].device.id == "one" && !changes[0].input);
  CHECK(changes[1].kind == DefaultChanged && changes[2].kind == CapabilitiesChanged);

  struct TestEndpoint {
    AudioDeviceInfo info;
  };
  using Devices = std::expected<std::vector<TestEndpoint>, Error>;
  Devices endpoints{ std::in_place };
  endpoints->push_back({ a });
  AudioInputConfig named{ .device = "Mic" };
  auto device = detail::SelectEndpoint(endpoints, named);
  CHECK(device && device->info.id == a.id);
  detail::PinEndpoint(named, device->info);
  endpoints->push_back({ b });
  CHECK(!detail::SelectEndpoint(endpoints, AudioInputConfig{ .device = "Mic" }));
  CHECK(detail::SelectEndpoint(endpoints, named)->info.id == "one");
  *endpoints = { TestEndpoint{ after[0] } };
  CHECK(detail::SelectEndpoint(endpoints, named).error().Code() == ErrorCode::DeviceLost);
  CHECK(detail::SelectEndpoint(endpoints, AudioInputConfig{})->info.id == "two");
  CHECK(detail::SelectEndpoint(endpoints, AudioOutputConfig{ .deviceId = "two" })->info.name == "Mic");
}
} // namespace

int main() {
  Validation();
  Blocks();
  Contention();
  Discovery();
}
