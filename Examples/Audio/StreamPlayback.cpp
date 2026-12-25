#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <filesystem>
#include <iostream>
#include <span>
#include <thread>
#include <utility>

#include <Dune/Audio.hpp>

// Decode a user-supplied audio file in bounded chunks and play it once.
// Never perform disk I/O or wait for queue space inside a device callback.
int main(int argc, char **argv) try {
  using namespace std::chrono_literals;
  if (argc != 2) {
    std::cerr << "Pass an audio file path to play.\n";
    return 1;
  }

  auto stream = dune::AudioStream::Open(std::filesystem::path{ argv[1] });
  if (!stream) {
    std::cerr << stream.error().Message() << '\n';
    return 1;
  }
  std::cout << stream->SampleRate() << " Hz, " << stream->Channels() << " source channels, "
            << stream->FrameCount() << " reported frames\n";
  const dune::AudioOutputConfig config{ .sampleRate = 48000 };
  auto output = dune::AudioOutput::Open(config);
  if (!output) {
    std::cerr << output.error().Message() << '\n';
    return 1;
  }

  dune::AudioMixer mixer{ config.sampleRate };
  mixer.SetGain(0.5f);
  auto &music = mixer.CreateBus().AddStream(std::move(*stream));
  std::cout << "Playing on " << output->Info().name << '\n';
  music.SetResampling(dune::ResamplingMode::WindowedSinc);
  if (auto result = music.StartBackgroundDecoding(); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  music.Play();
  std::array<dune::StereoFrame, 1024> block;
  while (music.Playing() || output->Available() < config.queueFrames) {
    if (!output->Check()) {
      // One explicit retry, without resetting the sound or mixer.
      if (auto reopened = output->Reopen(); !reopened) {
        std::cerr << reopened.error().Message() << '\n';
        return 1;
      }
    }
    // Poll on the control thread. The worker performs the actual reads and seeks.
    if (auto queued = music.Refill(); !queued) {
      std::cerr << queued.error().Message() << '\n';
      return 1;
    }
    const auto count = std::min({ block.size(), output->Available(), music.ReadyFrames() });
    if (!count) {
      std::this_thread::sleep_for(1ms);
      continue;
    }
    auto frames = std::span{ block }.first(count);
    mixer.Render(frames);
    if (output->Write(frames) != frames.size()) {
      std::cerr << "Audio queue changed unexpectedly.\n";
      return 1;
    }
  }
  music.StopBackgroundDecoding();
  std::cout << music.UnderrunFrames() << " starved voice frames\n";
  // An empty Dune queue can still leave one or more hardware buffers in flight.
  std::this_thread::sleep_for(100ms);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
