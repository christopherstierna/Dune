#include <iostream>
#include <stdexcept>

#include <Dune/Audio.hpp>

// Export the response of an offline effect to one stereo impulse. No recording or playback.
int main(int argc, char **argv) try {
  using namespace dune;
  if (argc != 2) {
    std::cout << "DuneAudioExport PATH.wav  (also .flac, .ogg, .opus)\n";
    return argc == 1 ? 0 : 1;
  }
  const std::filesystem::path path{ argv[1] };
  const auto extension = path.extension();
  const auto format = extension == ".wav"    ? AudioFormat::Wave
                      : extension == ".flac" ? AudioFormat::Flac
                      : extension == ".ogg"  ? AudioFormat::Vorbis
                      : extension == ".opus" ? AudioFormat::Opus
                                             : throw std::invalid_argument("Unknown file extension");
  AudioMixer mixer{ 48000 };
  auto &bus = mixer.CreateBus();
  auto &voice = bus.AddSound(AudioBuffer{ 48000, { { .75f, -.5f } } });
  bus.Effects().Append({ AudioDelay{ .1f, .4f }, .35f });
  voice.Play();
  std::vector<StereoFrame> frames(48000);
  mixer.Render(frames);
  AudioBuffer clip{ 48000, std::move(frames) };
  if (auto saved = SaveAudio(clip, path, format); !saved) {
    throw std::runtime_error(saved.error().Message());
  }
  std::cout << "Saved " << clip.Frames().size() << " frames to " << path << '\n';
  auto reopened = ImportAudio(path);
  if (!reopened) {
    std::cerr << "Reopening failed: " << reopened.error().Message() << '\n';
    return 1;
  }
  std::cout << "Decoded " << reopened->Frames().size() << " frames at " << reopened->SampleRate() << " Hz\n";
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
