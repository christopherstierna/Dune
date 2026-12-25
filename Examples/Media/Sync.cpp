#include "../Audio/DefaultInput.hpp"
#include "Timeline.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;
using namespace dune;

void Print(CaptureStamp video, const example::Match &match) {
  std::cout << "Video " << video.sequence << " -> audio " << match.block << " + " << match.offset
            << " frames, block skew " << match.skew.count() * 1000 << " ms"
            << (match.estimated ? " (estimated)" : " (device)") << (match.reset ? " reset" : "") << '\n';
}

void Simulate() {
  std::cout << "Simulated device timestamps, 48 kHz audio and 30 fps video. No devices opened.\n";
  example::Timeline timeline;
  const Clock::time_point start{};
  for (unsigned i = 0; i < 20; ++i) {
    timeline.Add({ 480, { start + i * 10ms, i * 480, false, i == 0 } }, 48000);
  }
  for (unsigned i = 0; i < 5; ++i) {
    const CaptureStamp video{ start + 12ms + i * 33333us, i, false, !i };
    Print(video, timeline.Locate(video).value());
  }
}

void Live() {
  auto camera = Camera::Open();
  if (!camera) {
    throw std::runtime_error(camera.error().Message());
  }
  auto input = example::OpenInput();
  if (!input) {
    throw std::runtime_error(input.error().Message());
  }
  const auto end = Clock::now() + 5s;
  auto check = Clock::now();
  std::array<float, 2048> pcm;
  std::optional<CaptureStamp> pending;
  example::Timeline timeline;
  unsigned matched{}, skipped{};
  while (Clock::now() < end) {
    if (Clock::now() >= check) {
      if (auto state = input->Check(); !state) {
        throw std::runtime_error(state.error().Message());
      }
      check = Clock::now() + 500ms;
    }
    for (unsigned i = 0; i < 32; ++i) {
      auto block = input->ReadInterleaved(pcm);
      if (!block) {
        throw std::runtime_error(block.error().Message());
      }
      if (!block->frames) {
        break;
      }
      timeline.Add(*block, input->SampleRate());
    }
    if (pending) {
      if (auto match = timeline.Locate(*pending)) {
        Print(*pending, *match);
        ++matched;
        pending.reset();
      }
    }
    auto next = camera->TryCaptureSample();
    if (!next) {
      throw std::runtime_error(next.error().Message());
    }
    if (*next) {
      if (pending) {
        ++skipped;
      }
      pending = (**next).stamp;
    }
    std::this_thread::sleep_for(1ms);
  }
  std::cout << matched << " matched, " << skipped + pending.has_value() << " unmatched, "
            << camera->DroppedFrames() << " known video drops, " << input->OverrunFrames()
            << " audio overruns\n";
  if (!matched) {
    throw std::runtime_error("No overlapping timestamps");
  }
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 1) {
    Simulate();
  } else if (argc == 2 && std::string_view{ argv[1] } == "--live") {
    Live();
  } else {
    std::cerr << "DuneMediaSync [--live]\n";
    return 1;
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
