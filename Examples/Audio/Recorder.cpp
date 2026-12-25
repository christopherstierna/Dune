#include "DefaultInput.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <thread>

#include <Dune/Audio/Writer.hpp>

int main(int argc, char **argv) try {
  using namespace std::chrono_literals;
  if ((argc != 3 && argc != 4) || std::string_view{ argv[1] } != "--record" || !*argv[2] ||
      (argc == 4 && !*argv[3])) {
    std::cout << "Record five seconds of mono PCM. Replaces the named file.\n"
              << "DuneAudioRecorder --record PATH.wav [input-id]\n";
    return argc == 1 ? 0 : 1;
  }
  auto input = example::OpenInput(argc == 4 ? argv[3] : "");
  if (!input) {
    throw std::runtime_error(input.error().Message());
  }
  auto file =
      dune::AudioWriter::Open(argv[2], { input->SampleRate(), input->Channels(), dune::WaveEncoding::Pcm24 });
  if (!file) {
    throw std::runtime_error(file.error().Message());
  }
  std::cout << "Recording from " << input->Info().name << " at " << input->SampleRate() << " Hz\n";
  const auto count = 5u * input->SampleRate();
  std::array<float, 2048> samples;
  const auto deadline = dune::Clock::now() + 10s;
  while (file->FrameCount() < count && dune::Clock::now() < deadline) {
    auto block = input->ReadInterleaved(samples);
    if (!block) {
      throw std::runtime_error(block.error().Message());
    }
    if (!block->frames) {
      if (auto status = input->Check(); !status) {
        throw std::runtime_error(status.error().Message());
      }
      std::this_thread::sleep_for(2ms);
      continue;
    }
    if (block->stamp.discontinuity && file->FrameCount()) {
      std::cerr << "Capture gap at frame " << block->stamp.sequence << '\n';
    }
    const auto frames = std::min<std::uint64_t>(block->frames, count - file->FrameCount());
    if (auto result = file->WriteInterleaved(std::span{ samples }.first(frames)); !result) {
      throw std::runtime_error(result.error().Message());
    }
  }
  if (auto status = file->Finalize(); !status) {
    throw std::runtime_error(status.error().Message());
  }
  std::cout << file->FrameCount() << " frames saved, " << input->OverrunFrames()
            << " dropped from the queue\n";
  return file->FrameCount() == count ? 0 : 1;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
