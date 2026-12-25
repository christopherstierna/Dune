#include "Check.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

#include <Dune/Audio.hpp>

namespace {
using namespace dune;

constexpr float nanValue = std::numeric_limits<float>::quiet_NaN();

bool Near(float a, float b) {
  return std::abs(a - b) < 0.00001f;
}

void Invalid(auto operation) {
  try {
    operation();
    CHECK(false);
  } catch (const std::invalid_argument &) {
  }
}

void Playback() {
  Invalid([] { AudioBuffer empty(48000, {}); });
  Invalid([] { AudioBuffer malformed(48000, { { 1, nanValue } }); });
  Invalid([] { AudioMixer slow(10); });

  AudioMixer mixer(16000);
  auto &group = mixer.CreateBus();
  auto &second = mixer.CreateBus();
  AudioBuffer original(8000, { { 0, 0 }, { 1, -1 }, { 0.5f, 0.5f } });
  const auto waveform = original.PeakEnvelope(2);
  CHECK(waveform.size() == 2 && waveform.front().right == 1 && waveform.back().left == 0.5f);
  Invalid([&] { (void)original.PeakEnvelope(0); });

  auto &first = group.AddSound(std::move(original));
  CHECK(!second.RemoveSound(first));
  Invalid([&] { first.SetSpeed(nanValue); });
  Invalid([&] { first.SetPan(2); });
  Invalid([&] { first.Seek(3); });
  Invalid([&] { first.SetLoop(LoopRegion{ 1, 1 }); });

  std::array<StereoFrame, 3> block;
  first.Play();
  mixer.Render(block);
  CHECK(block[0].left == 0 && block[1].left == 0.5f && block[2].right == -1);
  first.Pause();
  mixer.Render(block);
  CHECK(first.Position() == 1.5 && block[1].left == 0);
  first.Play();
  mixer.Render(block);
  CHECK(block[0].left == 0.75f && block[2].right == 0.5f);
  CHECK(!first.Playing() && first.Position() == 3);
  CHECK(first.TakeCompletion() && !first.TakeCompletion());

  first.SetPitch(12);
  first.SetLoop(LoopRegion{ 1, 3 });
  first.Seek(0);
  first.Play();
  mixer.Render(block);
  CHECK(block[0].left == 0 && block[1].left == 1 && block[2].left == 0.5f);
  CHECK(first.Position() == 1 && first.Playing());

  first.SetSpeed(63);
  mixer.Render(block);
  CHECK(first.Position() == 1.5);
  first.Stop();
  CHECK(!first.Playing() && first.Position() == 0 && !first.TakeCompletion());
  CHECK(group.RemoveSound(first));

  // Natural completion can leave a tail. Explicit stop resets the delay line.
  auto &echo = group.AddSound(AudioBuffer{ 16000, { { 1, 1 } } });
  echo.Effects().Append({ AudioDelay{ 0.000125f, 0.5f } });
  echo.Play();
  mixer.Render(block);
  CHECK(echo.TakeCompletion() && block.back().left == 1);
  echo.Stop();
  echo.Play();
  mixer.Render(block);
  CHECK(block[0].left == 0 && block[1].left == 0 && block[2].left == 1);
  CHECK(mixer.RemoveBus(second));
}

void PlaybackTiming() {
  for (const auto sourceRate : { 44100u, 48000u }) {
    const auto outputRate = sourceRate == 44100 ? 48000u : 44100u;
    AudioMixer mixer(outputRate);
    auto &voice =
        mixer.CreateBus().AddSound(AudioBuffer{ sourceRate, std::vector<StereoFrame>(sourceRate, { 1, 1 }) });
    std::vector<StereoFrame> output(outputRate);
    voice.Play();
    CHECK(voice.ReadyFrames() == outputRate);
    mixer.Render(std::span{ output }.first(outputRate - 1));
    CHECK(voice.Playing() && voice.ReadyFrames() == 1 && !voice.TakeCompletion());
    mixer.Render(std::span{ output }.last(1));
    CHECK(output.back().left == 1 && voice.Position() == sourceRate && !voice.Playing());
    CHECK(voice.ReadyFrames() == 0 && voice.TakeCompletion() && !voice.TakeCompletion());
    mixer.Render(std::span{ output }.first(1));
    CHECK(output.front().left == 0);

    // At twice the pitch the last half-second loops four times per second.
    voice.Play();
    mixer.Render(std::span{ output }.first(1));
    const auto loopStart = sourceRate / 2;
    voice.SetLoop(LoopRegion{ loopStart, sourceRate });
    voice.Seek(loopStart);
    voice.SetPitch(12);
    for (unsigned pass = 0; pass < 4; ++pass) {
      mixer.Render(std::span{ output }.first(outputRate / 4));
      CHECK(voice.Position() == loopStart && voice.Playing() && !voice.TakeCompletion());
    }
  }
}

void Resampling() {
  std::vector<StereoFrame> frames(4097);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    // At 2:1 decimation, the left channel aliases to DC without filtering.
    frames[i] = { i % 2 ? -0.75f : 0.75f, 0.25f };
  }
  AudioBuffer original(48000, std::move(frames));
  const auto filtered = original.Resampled(24000);
  const auto linear = original.Resampled(24000, ResamplingMode::Linear);
  CHECK(filtered.SampleRate() == 24000 && filtered.Frames().size() == 2049);
  CHECK(linear.Frames().size() == filtered.Frames().size());
  for (std::size_t i = 0; i < filtered.Frames().size(); ++i) {
    CHECK(Near(filtered.Frames()[i].right, 0.25f));
    CHECK(linear.Frames()[i].left == 0.75f);
    if (i >= 16 && i + 16 < filtered.Frames().size()) {
      CHECK(std::abs(filtered.Frames()[i].left) < 0.0002f);
    }
  }
  CHECK(original.Resampled(48000).Frames().data() == original.Frames().data());
  const auto upsampled = original.Resampled(96000);
  CHECK(upsampled.Frames().size() == 8194);
  for (std::size_t i = 0; i < original.Frames().size(); ++i) {
    CHECK(upsampled.Frames()[i * 2].left == original.Frames()[i].left);
    CHECK(Near(upsampled.Frames()[i * 2 + 1].right, 0.25f));
  }
  Invalid([&] { (void)original.Resampled(0); });
  // Exercise an unknown mode from a serialized setting.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  Invalid([&] { (void)original.Resampled(44100, static_cast<ResamplingMode>(8)); });
  bool rejected{};
  try {
    (void)original.Resampled(24000, ResamplingMode::Linear, 2048);
  } catch (const std::length_error &) {
    rejected = true;
  }
  CHECK(rejected);
  AudioMixer mixer(44100);
  auto &voice = mixer.CreateBus().AddSound(original);
  voice.SetResampling(ResamplingMode::WindowedSinc);
  voice.SetLoop(LoopRegion{ 3, 4 });
  voice.Seek(3);
  voice.SetSpeed(63);
  voice.Play();
  std::array<StereoFrame, 32> block;
  mixer.Render(block);
  CHECK(
      std::ranges::all_of(block, [](StereoFrame f) { return Near(f.left, -0.75f) && Near(f.right, 0.25f); }));
  voice.SetResampling(ResamplingMode::Linear);
  mixer.Render(block);
  CHECK(block.back().left == -0.75f);
}

void Routing() {
  AudioMixer mixer;
  auto &bus = mixer.CreateBus();
  AudioBuffer clip(48000, std::vector<StereoFrame>(16, { 1, 1 }));
  auto &left = bus.AddSound(clip);
  auto &right = bus.AddSound(clip);
  left.SetPan(-1);
  right.SetPan(1);
  left.Play();
  Crossfade(left, right, 2);

  std::array<StereoFrame, 3> block;
  mixer.Render(block);
  CHECK(block[0].left == 1 && block[0].right == 0);
  CHECK(block[1].left == 0.5f && block[1].right == 0.5f);
  CHECK(block[2].left == 0 && block[2].right == 1);

  right.Effects().Append({ AudioLimiter{ 0.5f } });
  bus.Effects().Append({ AudioLimiter{ 0.4f } });
  bus.SetGain(0.5f);
  bus.SetSend(0.5f);
  mixer.SendEffects().Append({ AudioLimiter{ 0.05f } });
  mixer.SetGain(2);
  mixer.Render(block);
  CHECK(Near(block[0].right, 0.5f));

  mixer.Effects().Append({ AudioLimiter{ 0.2f } });
  mixer.MixInto(block);
  CHECK(Near(block[1].right, 0.4f));
  mixer.SetMuted(true);
  mixer.Render(block);
  CHECK(block[0].right == 0 && right.Position() == 12);
  Invalid([&] { Crossfade(left, left, 1); });
}

void Effects() {
  EffectChain chain(8000);
  chain.Append({ AudioDelay{ 0.00025f, 0.5f } });
  std::array<StereoFrame, 5> block{ StereoFrame{ 1, -1 } };
  chain.Process(block);
  CHECK(block.front().left == 0 && block[2].right == -1 && block[4].left == 0.5f);
  chain.SetMix(0, 1, true);
  CHECK(chain.Process(StereoFrame{ 3, 0 }).left == 3);
  chain.Clear();
  chain.Append({ AudioLimiter{ 0.25f }, 0.5f });
  CHECK(chain.Process(StereoFrame{ 1, 0 }).left == 0.625f);
  chain.Clear();
  chain.Append({ AudioCompressor{ 0.25f, 2, 0, 0 } });
  CHECK(Near(chain.Process(StereoFrame{ 1, -1 }).left, 0.5f));
  Invalid([&] { chain.Append({ AudioDelay{ nanValue } }); });
  Invalid([&] { chain.Append({ AudioFilter{ FilterType::LowPass, 4000 } }); });
  Invalid([&] { chain.Append({ AudioChorus{ 0.001f, 0.002f } }); });

  for (const auto environment :
       { AudioEnvironment::SmallRoom, AudioEnvironment::LargeHall, AudioEnvironment::Cave,
         AudioEnvironment::Cathedral, AudioEnvironment::Outdoor, AudioEnvironment::Underwater,
         AudioEnvironment::Tunnel }) {
    chain.Clear();
    auto preset = EnvironmentEffects(environment);
    CHECK(!preset.empty());
    preset.front().wet = 0.5f;
    for (const auto &effect : preset) {
      chain.Append(effect);
    }

    bool tail = false;
    for (unsigned i = 0; i < 4000; ++i) {
      const auto sample = chain.Process(i == 0 ? StereoFrame{ 1, 1 } : StereoFrame{});
      CHECK(std::isfinite(sample.left) && std::isfinite(sample.right));
      tail |= i > 0 && std::abs(sample.left) > 0.0001f;
    }
    CHECK(tail);
  }

  chain.Clear();
  chain.Append({ AudioFilter{ FilterType::Peak, 1100, 0.7f, 2 } });
  chain.Append({ AudioFilter{ FilterType::HighPass } });
  chain.Append({ AudioFilter{ FilterType::BandPass } });
  chain.Append({ AudioDistortion{} });
  chain.Append({ AudioTremolo{} });
  chain.Append({ AudioChorus{ 0.003f, 0.002f, 0.3f, 0.6f } });
  for (int i = 0; i < 8000; ++i) {
    const auto sample = chain.Process(StereoFrame{ 0.4f, -0.4f });
    CHECK(std::isfinite(sample.left) && std::isfinite(sample.right));
    if (i == 7999) {
      CHECK(std::abs(sample.left) < 0.0001f);
    }
  }
}

void Spatial() {
  AudioSource source{ .position = { 2, 0, 0 }, .velocity = { -30, 0, 0 } };
  auto spatial = Spatialize({}, source);
  CHECK(spatial.pan == 1 && spatial.gain == 0.5f && spatial.doppler > 1);
  source.model = Attenuation::Linear;
  source.maxDistance = 3;
  CHECK(Spatialize({}, source).gain == 0.5f);
  source.model = Attenuation::Exponential;
  source.rolloff = 2;
  CHECK(Spatialize({}, source).gain == 0.25f);
  source.innerAngle = 0.5f;
  source.outerAngle = 1;
  CHECK(Spatialize({}, source).gain == 0);
  source.position = {};
  CHECK(Spatialize({}, source).gain == 1);
  Invalid([&] { (void)Spatialize(AudioListener{ .up = {} }, source); });
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  source.model = static_cast<Attenuation>(8);
  Invalid([&] { (void)Spatialize({}, source); });
  source.position.x = 2;
  Invalid([&] { (void)Spatialize({}, source); });
}

void Queues() {
  Invalid([] { AudioFifo queue(7); });
  Invalid([] { AudioFifo queue(8, 0); });
  Invalid([] { AudioFifo queue(8, 9); });
  for (const auto channels : { 1u, 2u, 4u, 6u, 8u }) {
    AudioFifo surround(4, channels);
    CHECK(surround.Channels() == channels);
    std::array<float, 48> source{};
    for (unsigned i = 0; i < 6 * channels; ++i) {
      source[i] = static_cast<float>(i + 1);
    }
    const auto input = std::span{ source }.first(6 * channels);
    CHECK(surround.WriteInterleaved(input) == 4);
    std::array<float, 48> output{};
    if (channels > 1) {
      CHECK(surround.ReadInterleaved(std::span{ output }.first(1)) == 0);
      CHECK(surround.Available() == 0);
    }
    CHECK(surround.ReadInterleaved(std::span{ output }.first(3 * channels)) == 3);
    CHECK(std::ranges::equal(input.first(3 * channels), std::span{ output }.first(3 * channels)));
    CHECK(surround.WriteInterleaved(input.subspan(4 * channels)) == 2);
    CHECK(surround.ReadInterleaved(std::span{ output }.first(4 * channels)) == 3);
    CHECK(std::ranges::equal(input.subspan(3 * channels), std::span{ output }.first(3 * channels)));
    CHECK(output[3 * channels] == 0 && surround.Available() == 4);
    const StereoFrame stereo{ 1, -0.5f };
    CHECK(surround.Write({ &stereo, 1 }) == 1);
    CHECK(surround.ReadInterleaved(std::span{ output }.first(channels)) == 1);
    CHECK(output[0] == (channels == 1 ? 0.25f : 1.0f));
    if (channels >= 2) {
      CHECK(output[1] == -0.5f);
      CHECK(
          std::ranges::all_of(std::span{ output }.subspan(2, channels - 2), [](float x) { return x == 0; }));
    }
    CHECK(surround.WriteInterleaved(input.first(channels)) == 1);
    StereoFrame converted;
    CHECK(surround.Read({ &converted, 1 }) == 1);
    const auto downmixed = DownmixFrame(input.first(channels), StandardChannelLayout(channels));
    CHECK(converted.left == downmixed.left && converted.right == downmixed.right);
  }
  AudioFifo queue(8);
  std::array<StereoFrame, 10> samples;
  samples.fill({ 1, -1 });
  CHECK(queue.Write(samples) == 8);
  CHECK(queue.Available() == 0);
  CHECK(queue.Read(samples) == 8);
  CHECK(samples[7].left == 1 && samples[8].left == 0);

  constexpr unsigned total = 10000;
  std::jthread producer([&] {
    for (unsigned i = 1; i <= total; ++i) {
      const StereoFrame frame{ static_cast<float>(i), 0 };
      while (!queue.Write({ &frame, 1 })) {
        std::this_thread::yield();
      }
    }
  });
  for (unsigned expected = 1; expected <= total;) {
    const auto count = queue.Read(samples);
    for (std::size_t i = 0; i < count; ++i) {
      CHECK(samples[i].left == static_cast<float>(expected++));
    }
  }
  CHECK(queue.Available() == 8);
  CHECK(!AudioOutput::Open({ .channels = 3 }));
}

struct TemporaryAudio {
  std::filesystem::path directory =
      std::filesystem::temp_directory_path() / ("DuneAudio-" + std::to_string(std::random_device{}()));
  std::filesystem::path path = directory / "Wave.wav";
  TemporaryAudio() {
    CHECK(std::filesystem::create_directory(directory));
  }
  ~TemporaryAudio() {
    std::error_code error;
    std::filesystem::remove(path, error);
    std::filesystem::remove(directory, error);
  }
};

void WaveBounds(const std::string &wave) {
  const auto decode = [](const std::string &file, AudioDecodeLimits limits = {}) {
    return ImportAudio(std::as_bytes(std::span{ file }), limits);
  };
  const auto reject = [&](const std::string &file) {
    const auto result = decode(file);
    CHECK(!result && result.error().Code() == ErrorCode::InvalidData);
  };
  const auto withChunks = [&](const std::string &chunks) {
    auto file = wave.substr(0, 12) + chunks;
    const auto size = file.size() - 8;
    for (unsigned i = 0; i < 4; ++i) {
      file[4 + i] = static_cast<char>((size >> (8 * i)) & 255);
    }
    return file;
  };

  // The outer RIFF size is correct, but only eight of the claimed 100 bytes exist.
  auto truncated = wave;
  truncated[40] = 100;
  reject(truncated);
  TemporaryAudio temp;
  std::ofstream(temp.path, std::ios::binary) << truncated;
  const auto stream = AudioStream::Open(temp.path);
  CHECK(!stream && stream.error().Code() == ErrorCode::InvalidData);

  auto shortRiff = wave;
  shortRiff[4] = 42; // The last sample exists outside the RIFF extent.
  reject(shortRiff);
  auto partial = wave;
  partial[40] = 7; // Three and a half frames, followed by padding.
  reject(partial);
  auto badAlignment = wave;
  badAlignment[32] = 0;
  reject(badAlignment);

  const auto format = wave.substr(12, 24);
  const auto data = wave.substr(36);
  const std::string junk{ "JUNK\3\0\0\0abc\0", 12 };
  reject(withChunks(format));
  reject(withChunks(data + format));
  reject(withChunks(format + format + data));
  reject(withChunks(format + data + data));
  reject(withChunks(format + data + junk.substr(0, 7)));
  reject(withChunks(format + data + junk.substr(0, 10)));

  // An odd-sized chunk needs a pad before the next header. Only payload bytes count.
  const auto padded = withChunks(format + junk + data + junk);
  const auto loaded = decode(padded, { .maxMetadataBytes = 6 });
  CHECK(loaded && loaded->Frames().size() == 4 && Near(loaded->Frames()[1].left, 0.5f));
  const auto excessive = decode(padded, { .maxMetadataBytes = 5 });
  CHECK(!excessive && excessive.error().Code() == ErrorCode::LimitExceeded);

  // Larger metadata must be skipped without attributing it to the PCM payload.
  std::string large{ "JUNK\0\0\x10\0", 8 };
  large.append(1024 * 1024, 'x');
  const auto tagged = withChunks(format + large + data);
  CHECK(decode(tagged, { .maxMetadataBytes = 1024 * 1024 }));
  CHECK(decode(tagged, { .maxMetadataBytes = 1024 * 1024 - 1 }).error().Code() == ErrorCode::LimitExceeded);

  // Extend fmt with a zero-length extension and store two 32-bit floats at 8 kHz.
  auto floating = format;
  floating[4] = 18; // Format length
  floating[8] = 3;  // IEEE float
  floating[16] = 0; // 32,000 bytes per second
  floating[17] = 125;
  floating[20] = 4;  // Block alignment
  floating[22] = 32; // Bits per sample
  floating.append(2, '\0');
  const std::string values{ "\x00\x00\x00\x3f\x00\x00\x80\xbf", 8 }; // 0.5 and -1
  const auto samples = withChunks(floating + data.substr(0, 8) + values);
  const auto floats = decode(samples, { .maxFrames = 2, .maxMetadataBytes = 2 });
  CHECK(floats && floats->Frames().size() == 2);
  CHECK(Near(floats->Frames()[0].left, 0.5f) && Near(floats->Frames()[1].right, -1));
  const auto extension = decode(samples, { .maxMetadataBytes = 1 });
  CHECK(!extension && extension.error().Code() == ErrorCode::LimitExceeded);

  std::string many;
  for (unsigned i = 0; i < 4095; ++i) {
    many.append("JUNK\0\0\0\0", 8);
  }
  const auto tooMany = decode(withChunks(format + many + data));
  CHECK(!tooMany && tooMany.error().Code() == ErrorCode::LimitExceeded);
}

void Streaming(const std::filesystem::path &path, const AudioBuffer &buffer) {
  const auto open = [&] {
    auto file = AudioStream::Open(path);
    CHECK(file);
    return std::move(*file);
  };
  AudioMixer mixer(8000);
  auto &group = mixer.CreateBus();
  Invalid([&] { (void)group.AddStream(open(), 1); });
  Invalid([&] { (void)group.AddStream(open(), std::numeric_limits<std::size_t>::max()); });
  auto &voice = group.AddStream(open(), 2);
  Invalid([&] { voice.SetResampling(ResamplingMode::WindowedSinc); });
  Invalid([&] { voice.Seek(4); });
  Invalid([&] { voice.SetLoop(LoopRegion{ 1, 5 }); });

  std::array<StereoFrame, 3> block;
  voice.Play();
  voice.FadeTo(0, 4);
  mixer.Render(block);
  CHECK(voice.Playing() && voice.Position() == 0 && voice.Gain() == 1 && !voice.TakeCompletion());
  CHECK(voice.UnderrunFrames() == block.size());
  CHECK(voice.Refill() == 2);
  mixer.Render(block); // Only one frame plus interpolation lookahead.
  CHECK(voice.Position() == 1 && voice.Gain() == 0.75f && block[1].left == 0);
  voice.Pause();
  CHECK(voice.Refill() == 2);
  mixer.Render(block);
  CHECK(voice.Position() == 1 && voice.Gain() == 0.75f);
  voice.Play();
  mixer.Render(block);
  CHECK(Near(block[0].left, 0.375f) && voice.Position() == 2);
  CHECK(voice.Refill() == 2);
  mixer.Render(block);
  CHECK(Near(block[0].left, -0.5f) && Near(block[1].right, 0.0625f));
  CHECK(!voice.Playing() && voice.Position() == 4 && voice.TakeCompletion() && !voice.TakeCompletion());
  CHECK(voice.Refill() == 0);
  voice.Play();
  CHECK(voice.Position() == 0 && voice.Refill() == 2);
  voice.Seek(2);
  CHECK(voice.Refill() == 2);
  voice.Stop();
  CHECK(voice.Refill() == 2 && !voice.Playing());
  voice.SetGain(1);
  voice.SetLoop(LoopRegion{ 1, 2 });
  voice.Seek(1);
  CHECK(voice.Refill() == 1);
  auto &resident = group.AddSound(buffer);
  CHECK(resident.Refill() == 4);
  resident.Play();
  Crossfade(resident, voice, 2);
  mixer.Render(block);
  CHECK(Near(block[0].left, 0) && Near(block[1].left, 0.5f) && Near(block[2].left, 0.5f));
  CHECK(voice.Position() == 1 && !voice.TakeCompletion());
  CHECK(group.RemoveSound(voice));

  // One 8 kHz source frame lasts exactly six output frames even across refills.
  AudioMixer upsampled(48000);
  auto &slow = upsampled.CreateBus().AddStream(open(), 2);
  slow.Play();
  std::array<StereoFrame, 6> samples;
  for (unsigned frame = 0; frame < 4; ++frame) {
    CHECK(slow.Refill() && slow.ReadyFrames() >= samples.size());
    upsampled.Render(samples);
    CHECK(slow.Position() == frame + 1);
  }
  CHECK(!slow.Playing() && slow.TakeCompletion() && slow.UnderrunFrames() == 0);

  // Compare identical voices frame by frame across ring wrap, loop seams,
  // large skips, pitch changes, fades, spatialization, effects and a bus send.
  for (const auto capacity : { 2u, 3u, 4u, 7u, 17u, 47u }) {
    AudioMixer cached(16000);
    AudioMixer streamed(16000);
    auto &left = cached.CreateBus();
    auto &right = streamed.CreateBus();
    left.SetSend(0.25f);
    right.SetSend(0.25f);
    auto &reference = left.AddSound(buffer);
    auto &track = right.AddStream(open(), capacity);
    for (auto *sound : { &reference, &track }) {
      if (capacity >= 17) {
        sound->SetResampling(ResamplingMode::WindowedSinc);
      }
      sound->Effects().Append({ AudioLimiter{ 0.75f } });
      sound->SetSpatialization({ .gain = 0.75f, .pan = 0.25f, .doppler = 1 });
      sound->SetLoop(LoopRegion{ 1, 4 });
      sound->FadeTo(0.5f, 20);
      sound->Play();
    }
    for (unsigned i = 0; i < 48; ++i) {
      for (auto *sound : { &reference, &track }) {
        if (i == 13) {
          sound->SetSpeed(13.5f);
        } else if (i == 24) {
          sound->SetPitch(0);
          sound->Seek(2);
          sound->SetLoop(LoopRegion{ 1, 3 });
        } else if (i == 31) {
          sound->SetLoop(std::nullopt);
        } else if (i == 42) {
          sound->Stop();
          sound->SetSpeed(6);
          sound->Play();
        }
      }
      const auto filled = track.Refill();
      CHECK(filled && *filled <= capacity);
      StereoFrame expected;
      StereoFrame actual;
      cached.Render({ &expected, 1 });
      streamed.Render({ &actual, 1 });
      CHECK(Near(actual.left, expected.left) && Near(actual.right, expected.right));
      CHECK(track.Position() == reference.Position() && track.Playing() == reference.Playing());
      CHECK(track.TakeCompletion() == reference.TakeCompletion());
    }
  }
}

std::string ChannelWave(unsigned channels, unsigned mask) {
  // One frame per channel. Exactly one isolated speaker plays each frame.
  const unsigned length = 2 * channels * channels;
  std::string file{ "RIFF" };
  const auto number = [&](unsigned value, unsigned size) {
    for (unsigned i = 0; i < size; ++i) {
      file += static_cast<char>(value >> (i * 8));
    }
  };
  number(60 + length, 4);
  file += "WAVEfmt ";
  number(40, 4);
  number(0xfffe, 2);
  number(channels, 2);
  number(48000, 4);
  number(48000 * 2 * channels, 4);
  number(2 * channels, 2);
  number(16, 2);
  number(22, 2);
  number(16, 2);
  number(mask, 4);
  number(1, 4);
  file.append("\0\0\x10\0\x80\0\0\xaa\0\x38\x9b\x71", 12);
  file += "data";
  number(length, 4);
  for (unsigned i = 0; i < channels; ++i) {
    for (unsigned c = 0; c < channels; ++c) {
      number(i == c ? 16384 : 0, 2);
    }
  }
  return file;
}

void WaitForAudio(Sound &voice) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (voice.Playing()) {
    const auto queued = voice.Refill();
    if (!queued) {
      std::cerr << "Background decode failed. " << queued.error().Message() << '\n';
    }
    CHECK(queued);
    if (!voice.Playing() || voice.ReadyFrames()) {
      return;
    }
    CHECK(std::chrono::steady_clock::now() < deadline);
    std::this_thread::yield();
  }
}

void Background() {
  TemporaryAudio temp;
  auto wave = ChannelWave(2, 3);
  wave.resize(68);
  const auto put = [&](unsigned offset, unsigned value) {
    for (unsigned i = 0; i < 4; ++i) {
      wave.at(offset + i) = static_cast<char>(value >> (i * 8));
    }
  };
  constexpr unsigned length = 8192;
  for (unsigned i = 0; i < length; ++i) {
    wave.append(4, '\0');
    // Vary both speakers independently so stale blocks are immediately visible.
    put(static_cast<unsigned>(wave.size()) - 4, (i * 65793u + 1329u) ^ 0xa5a55a5au);
  }
  put(4, static_cast<unsigned>(wave.size()) - 8);
  put(64, length * 4);
  std::ofstream(temp.path, std::ios::binary) << wave;
  const auto pcm = ImportAudio(temp.path);
  CHECK(pcm);
  const auto open = [&] {
    auto file = AudioStream::Open(temp.path);
    CHECK(file);
    return std::move(*file);
  };
  for (const bool background : { false, true }) {
    AudioMixer mixer(36000);
    auto &voice = mixer.CreateBus().AddStream(open(), 5);
    voice.Play();
    if (background) {
      CHECK(voice.StartBackgroundDecoding());
    }
    WaitForAudio(voice);
    CHECK(voice.ReadyFrames() == 3);
    std::array<StereoFrame, 3> samples{};
    mixer.Render(std::span{ samples }.first(1));
    CHECK(voice.ReadyFrames() == 2);
    mixer.Render(std::span{ samples }.first(voice.ReadyFrames()));
    CHECK(voice.UnderrunFrames() == 0 && !voice.ReadyFrames());
  }

  for (const auto capacity : { 2u, 7u, 17u, 31u, 257u }) {
    AudioMixer cached(32000);
    AudioMixer streamed(32000);
    auto &reference = cached.CreateBus().AddSound(*pcm);
    auto &bus = streamed.CreateBus();
    auto &track = bus.AddStream(open(), capacity);
    CHECK(!track.BackgroundDecoding() && !track.ReadyFrames());
    CHECK(!reference.StartBackgroundDecoding());
    for (auto *voice : { &reference, &track }) {
      if (capacity >= 17) {
        voice->SetResampling(ResamplingMode::WindowedSinc);
      }
      voice->SetLoop(LoopRegion{ 5, 317 });
      voice->Play();
    }
    CHECK(track.StartBackgroundDecoding() && track.StartBackgroundDecoding() && track.BackgroundDecoding());
    for (unsigned i = 0; i < 1600; ++i) {
      for (auto *voice : { &reference, &track }) {
        if (i == 180) {
          voice->SetSpeed(0.5f);
        } else if (i == 418) {
          voice->Seek(168);
        } else if (i == 483) {
          voice->SetLoop(LoopRegion{ 31, 35 });
        } else if (i == 571) {
          voice->SetLoop(LoopRegion{ 63, 64 });
        } else if (i == 652) {
          voice->SetLoop(std::nullopt);
          voice->SetSpeed(1);
        } else if (i == 1051) {
          voice->Pause();
          CHECK(!voice->ReadyFrames());
          voice->Play();
        } else if (i == 1178) {
          voice->Stop();
          voice->Play();
        } else if (i == 1452) {
          voice->Seek(length - 111);
        }
      }
      if (i == 772) {
        track.StopBackgroundDecoding();
        CHECK(!track.BackgroundDecoding());
      }
      if (i == 875) {
        CHECK(track.StartBackgroundDecoding());
      }
      WaitForAudio(track);
      StereoFrame expected, actual;
      cached.Render({ &expected, 1 });
      streamed.Render({ &actual, 1 });
      if (!(Near(expected.left, actual.left) && Near(expected.right, actual.right))) {
        std::cerr << "Mismatch at " << i << " with capacity " << capacity << " and position "
                  << track.Position() << " expected " << expected.left << " got " << actual.left << '\n';
      }
      CHECK(Near(expected.left, actual.left) && Near(expected.right, actual.right));
      CHECK(track.Position() == reference.Position() && track.Playing() == reference.Playing());
      CHECK(track.TakeCompletion() == reference.TakeCompletion());
    }
    CHECK(!track.Playing() && track.UnderrunFrames() == 0);
    track.Play();
    for (unsigned i = 0; i < 1000; ++i) {
      track.Seek((i * 379u) % length);
      CHECK(track.Refill());
    }
    track.Seek(701);
    WaitForAudio(track);
    StereoFrame actual;
    streamed.Render({ &actual, 1 });
    CHECK(track.Position() == 702.5);
    track.Stop();
    track.StopBackgroundDecoding();
    CHECK(track.Refill() == capacity);
    CHECK(bus.RemoveSound(track));
  }
  AudioMixer mixer;
  auto &group = mixer.CreateBus();
  // Exercise cancellation before the worker starts, while it runs, and after publication.
  for (unsigned i = 0; i < 40; ++i) {
    auto &voice = group.AddStream(open(), 4096);
    CHECK(voice.StartBackgroundDecoding());
    if (i % 2) {
      voice.Play();
      WaitForAudio(voice);
    }
    CHECK(group.RemoveSound(voice));
  }
}

void Surround() {
  using enum AudioChannel;
  CHECK(StandardChannelLayout(0).empty() && StandardChannelLayout(9).empty());
  for (unsigned i = 1; i <= 8; ++i) {
    CHECK(StandardChannelLayout(i).size() == i);
  }
  CHECK(DownmixFrame({}, StandardChannelLayout(2)).left == 0);
  for (const auto &[channels, mask] :
       { std::pair{ 4u, 0x33u }, std::pair{ 6u, 0x3fu }, std::pair{ 6u, 0x60fu }, std::pair{ 8u, 0x63fu } }) {
    const auto wave = ChannelWave(channels, mask);
    const auto bytes = std::as_bytes(std::span{ wave });
    const auto decoded = ImportAudio(bytes, { .maxFrames = channels, .maxMetadataBytes = 24 });
    if (!decoded) {
      std::cerr << "Failed on " << channels << " channels. " << decoded.error().Message() << '\n';
    }
    CHECK(decoded && decoded->Frames().size() == channels);
    CHECK(ImportAudio(bytes, { .maxMetadataBytes = 23 }).error().Code() == ErrorCode::LimitExceeded);
    CHECK(ImportAudio(bytes, { .maxFrames = channels - 1 }).error().Code() == ErrorCode::LimitExceeded);
    TemporaryAudio temp;
    std::ofstream(temp.path, std::ios::binary) << wave;
    auto stream = AudioStream::Open(temp.path);
    CHECK(stream && stream->Channels() == channels);
    CHECK(stream->FrameCount() == channels);
    if (mask == 0x60f) {
      CHECK(stream->Layout()[4] == SideLeft && stream->Layout()[5] == SideRight);
    } else {
      CHECK(std::ranges::equal(stream->Layout(), StandardChannelLayout(channels)));
    }
    std::array<float, 64> samples{};
    CHECK(stream->ReadInterleaved(std::span{ samples }.first(1)).error().Code() ==
          ErrorCode::InvalidArgument);
    CHECK(stream->Position() == 0);
    CHECK(stream->ReadInterleaved(std::span{ samples }.first(channels * channels)) == channels);
    for (unsigned i = 0; i < channels; ++i) {
      for (unsigned j = 0; j < channels; ++j) {
        CHECK(samples[i * channels + j] == (i == j ? 0.5f : 0.0f));
      }
      const auto frame = decoded->Frames()[i];
      const auto label = stream->Layout()[i];
      const auto gain = 0.35355339f;
      const auto left = label == FrontLeft
                            ? 0.5f
                            : (label == Center || label == BackLeft || label == SideLeft ? gain : 0.0f);
      const auto right = label == FrontRight
                             ? 0.5f
                             : (label == Center || label == BackRight || label == SideRight ? gain : 0.0f);
      CHECK(Near(frame.left, left) && Near(frame.right, right));
    }
    CHECK(stream->Seek(1));
    std::array<StereoFrame, 1> first;
    CHECK(stream->Read(first) == 1 && first[0].right == 0.5f);
    CHECK(stream->Position() == 2);
  }
  for (const auto &[data, code] : { std::pair{ ChannelWave(6, 0x33), ErrorCode::InvalidData },
                                    std::pair{ ChannelWave(4, 0xc3), ErrorCode::Unsupported },
                                    std::pair{ ChannelWave(9, 0), ErrorCode::Unsupported } }) {
    CHECK(ImportAudio(std::as_bytes(std::span{ data })).error().Code() == code);
  }
}

void Import() {
  static_assert(std::is_nothrow_move_constructible_v<AudioStream> &&
                !std::is_copy_constructible_v<AudioStream>);
  static_assert(std::is_nothrow_move_constructible_v<AudioOutput> &&
                !std::is_copy_constructible_v<AudioOutput>);
  // Four signed 16-bit mono samples at 8 kHz, independent of host byte order.
  constexpr unsigned char wave[]{ 'R', 'I', 'F', 'F', 44, 0, 0, 0, 'W', 'A', 'V', 'E', 'f',
                                  'm', 't', ' ', 16,  0,  0, 0, 1, 0,   1,   0,   64,  31,
                                  0,   0,   128, 62,  0,  0, 2, 0, 16,  0,   'd', 'a', 't',
                                  'a', 8,   0,   0,   0,  0, 0, 0, 64,  0,   128, 0,   32 };
  const auto bytes = std::as_bytes(std::span{ wave });
  for (std::size_t size = 0; size < bytes.size(); ++size) {
    CHECK(!ImportAudio(bytes.first(size)));
  }
  CHECK(ImportAudio(bytes, { .maxEncodedBytes = 10 }).error().Code() == ErrorCode::LimitExceeded);

  // FLAC tag declarations must fit in the metadata block before a codec sees them.
  std::array<std::byte, 55> malformed{};
  malformed[0] = std::byte{ 'f' };
  malformed[1] = std::byte{ 'L' };
  malformed[2] = std::byte{ 'a' };
  malformed[3] = std::byte{ 'C' };
  malformed[7] = std::byte{ 34 };    // STREAMINFO length
  malformed[42] = std::byte{ 0x84 }; // Last block, Vorbis comments
  malformed[45] = std::byte{ 8 };
  malformed[50] = std::byte{ 1 }; // No space for the declared comment
  CHECK(ImportAudio(malformed).error().Code() == ErrorCode::InvalidData);
  CHECK(ImportAudio(malformed, { .maxMetadataBytes = 32 }).error().Code() == ErrorCode::LimitExceeded);

  TemporaryAudio temp;
  CHECK(ImportAudio(temp.path).error().Code() == ErrorCode::Io);
#if defined(__APPLE__) && !defined(DUNE_TEST_PORTABLE_CODECS)
  CHECK(GetAudioBackend() == AudioBackend::CoreAudio);
#else
  CHECK(GetAudioBackend() == AudioBackend::Miniaudio);
#endif

  auto loaded = ImportAudio(bytes, { .maxEncodedBytes = bytes.size(), .maxFrames = 4 });
  if (!loaded) {
    std::cerr << loaded.error().Message() << '\n';
  }
  CHECK(loaded && loaded->Frames().size() == 4 && loaded->SampleRate() == 8000);
  CHECK(Near(loaded->Frames()[1].left, 0.5f) && Near(loaded->Frames()[2].right, -1));
  CHECK(ImportAudio(bytes, { .maxFrames = 3 }).error().Code() == ErrorCode::LimitExceeded);

  const std::string contents(reinterpret_cast<const char *>(wave), sizeof(wave));
  WaveBounds(contents);
  std::istringstream input(contents);
  input.exceptions(std::ios::failbit | std::ios::badbit);
  CHECK(ImportAudio(input));
  std::istringstream limited(contents);
  CHECK(ImportAudio(limited, { .maxEncodedBytes = 8 }).error().Code() == ErrorCode::LimitExceeded);

  std::ofstream(temp.path, std::ios::binary) << contents;
  CHECK(ImportAudio(temp.path));
  Streaming(temp.path, *loaded);
  auto invalidPath = temp.path;
  invalidPath += std::string{ "\0.wav", 5 };
  const auto invalid = ImportAudio(invalidPath);
  CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);
  const auto emptyPath = AudioStream::Open({});
  CHECK(!emptyPath && emptyPath.error().Code() == ErrorCode::InvalidArgument);
  auto stream = AudioStream::Open(temp.path);
  CHECK(stream && stream->Channels() == 1);
  CHECK(stream->Format() == AudioFormat::Wave && stream->FrameCount() == 4);
  auto moved = std::move(*stream);
  std::array<StereoFrame, 3> block;
  CHECK(moved.Read(block) == 3 && moved.Position() == 3);
  CHECK(moved.Read(block) == 1 && moved.Read(block) == 0);
  CHECK(!moved.Seek(4) && moved.Seek(1));
  CHECK(moved.Read(block) == 3 && Near(block[0].right, 0.5f));
}

void ImportSilence(const char *filename, std::size_t metadataBytes) {
  const auto path = std::filesystem::path{ DUNE_TEST_AUDIO } / filename;
  std::ifstream input(path, std::ios::binary);
  CHECK(input);
  const std::string contents{ std::istreambuf_iterator<char>{ input }, {} };
  const auto bytes = std::as_bytes(std::span{ contents });
  const AudioDecodeLimits limits{ .maxEncodedBytes = bytes.size(), .maxMetadataBytes = metadataBytes };

  const auto loaded = ImportAudio(path, limits);
  if (!loaded) {
    std::cerr << filename << " " << loaded.error().Message() << '\n';
  }
  CHECK(loaded && loaded->SampleRate() == 48000);
  const auto frames = loaded->Frames().size();
  // MP3 decoders may differ in how they trim priming and end padding.
  if (path.extension() == ".mp3") {
    CHECK(frames >= 6 * 1152 && frames <= 8 * 1152);
  } else {
    CHECK(frames == 512);
  }
  const auto silent = [](StereoFrame sample) { return Near(sample.left, 0) && Near(sample.right, 0); };
  CHECK(std::ranges::all_of(loaded->Frames(), silent));

  const auto memory = ImportAudio(bytes, limits);
  CHECK(memory && memory->Frames().size() == frames);
  std::istringstream encoded(contents);
  const auto buffered = ImportAudio(encoded, limits);
  CHECK(buffered && buffered->Frames().size() == frames);

  auto stream = AudioStream::Open(path, limits);
  CHECK(stream && stream->SampleRate() == 48000 && stream->Channels() == 2);
  std::array<StereoFrame, 127> block;
  for (std::size_t position = 0; position < frames;) {
    block.fill({ 1, -1 });
    const auto count = stream->Read(block);
    CHECK(count && *count == std::min(frames - position, block.size()));
    CHECK(std::ranges::all_of(std::span{ block }.first(*count), silent));
    position += *count;
    CHECK(stream->Position() == position);
  }
  CHECK(stream->Read(block) == 0);

  // Decoder estimates can include padding. Completion follows decoded EOF.
  auto track = AudioStream::Open(path, limits);
  CHECK(track);
  AudioMixer mixer;
  auto &voice = mixer.CreateBus().AddStream(std::move(*track), 192);
  voice.Play();
  for (std::size_t offset = 0; offset < frames; offset += block.size()) {
    const auto filled = voice.Refill();
    CHECK(filled && *filled <= 192);
    mixer.Render(block);
    CHECK(voice.Position() == std::min(frames, offset + block.size()));
    CHECK(std::ranges::all_of(block, silent));
  }
  CHECK(!voice.Playing() && voice.TakeCompletion() && !voice.TakeCompletion());

  if (path.extension() != ".wav") {
    auto invalid = AudioStream::Open(path, limits);
    CHECK(invalid);
    auto &shortTrack = mixer.CreateBus().AddStream(std::move(*invalid), 16384);
    shortTrack.SetLoop(LoopRegion{ 0, frames + 1 });
    shortTrack.Play();
    const auto failed = shortTrack.Refill();
    CHECK(!failed && failed.error().Code() == ErrorCode::InvalidData);
    CHECK(!shortTrack.Playing() && !shortTrack.TakeCompletion());
    const auto retry = shortTrack.Refill();
    CHECK(!retry && retry.error().Code() == ErrorCode::InvalidState);
    auto background = AudioStream::Open(path, limits);
    CHECK(background);
    auto &truncated = mixer.CreateBus().AddStream(std::move(*background), 16384);
    truncated.SetLoop(LoopRegion{ 0, frames + 1 });
    truncated.Play();
    CHECK(truncated.StartBackgroundDecoding());
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (truncated.Playing()) {
      const auto status = truncated.Refill();
      if (!status) {
        CHECK(status.error().Code() == ErrorCode::InvalidData);
        break;
      }
      CHECK(std::chrono::steady_clock::now() < deadline);
      std::this_thread::yield();
    }
    CHECK(!truncated.Playing() && !truncated.TakeCompletion());
  }

  const auto tooManyFrames = ImportAudio(bytes, { .maxFrames = frames - 1 });
  CHECK(!tooManyFrames && tooManyFrames.error().Code() == ErrorCode::LimitExceeded);
  if (metadataBytes) {
    const auto excessive = ImportAudio(bytes, { .maxMetadataBytes = metadataBytes - 1 });
    CHECK(!excessive && excessive.error().Code() == ErrorCode::LimitExceeded);
    const auto truncated = ImportAudio(bytes.first(metadataBytes));
    CHECK(!truncated && truncated.error().Code() == ErrorCode::InvalidData);
  }
}

void ImportPulse(const char *filename, AudioFormat format, std::size_t metadata) {
  const auto path = std::filesystem::path{ DUNE_TEST_AUDIO } / filename;
  std::ifstream input(path, std::ios::binary);
  CHECK(input);
  const std::string contents{ std::istreambuf_iterator<char>{ input }, {} };
  const auto bytes = std::as_bytes(std::span{ contents });
  const AudioDecodeLimits limits{ .maxEncodedBytes = bytes.size(), .maxMetadataBytes = metadata };
  if (metadata) {
    const auto rejected = ImportAudio(bytes, { .maxMetadataBytes = metadata - 1 });
    CHECK(!rejected && rejected.error().Code() == ErrorCode::LimitExceeded);
  }
  if (format == AudioFormat::Vorbis || format == AudioFormat::Opus) {
    const auto invalid = [&](std::string corrupted) {
      auto result = ImportAudio(std::as_bytes(std::span{ corrupted }));
      CHECK(!result && result.error().Code() == ErrorCode::InvalidData);
    };
    invalid(contents.substr(0, contents.size() - 1));
    invalid(contents + contents);
    auto broken = contents;
    broken[5] = 3; // First packet incorrectly continues a preceding page.
    invalid(broken);
    broken = contents;
    const auto tags = broken.find(format == AudioFormat::Vorbis ? "\x03vorbis" : "OpusTags");
    CHECK(tags != std::string::npos);
    const auto vendor = tags + (format == AudioFormat::Vorbis ? 7 : 8);
    broken.replace(vendor, 4, 4, static_cast<char>(255));
    invalid(broken);
    broken = contents;
    const auto vendorSize = static_cast<unsigned char>(contents[vendor]);
    broken.replace(vendor + 4 + vendorSize, 4, 4, static_cast<char>(255));
    invalid(broken);
  }

  auto stream = AudioStream::Open(path, limits);
#ifndef DUNE_TEST_VORBIS
  if (format == AudioFormat::Vorbis) {
    CHECK(!stream && stream.error().Code() == ErrorCode::Unsupported);
    return;
  }
#endif
#ifndef DUNE_TEST_OPUS
  if (format == AudioFormat::Opus && !stream) {
    CHECK(stream.error().Code() == ErrorCode::Unsupported);
    return; // Native Ogg Opus support depends on the macOS version.
  }
#endif
  if (!stream) {
    std::cerr << filename << " failed to open. " << stream.error().Message() << '\n';
  }
  CHECK(stream && stream->Format() == format && stream->SampleRate() == 48000 && stream->Channels() == 2);
  const auto loaded = ImportAudio(path, limits);
  const auto memory = ImportAudio(bytes, limits);
  std::istringstream encoded(contents);
  const auto buffered = ImportAudio(encoded, limits);
  CHECK(loaded && memory && buffered);
  const auto frames = loaded->Frames();
  CHECK(frames.size() >= 4096 && frames.size() <= 6912);
  if (format != AudioFormat::Mp3) {
    CHECK(frames.size() == 4096 && stream->FrameCount() == 4096);
  }
  CHECK(memory->Frames().size() == frames.size() && buffered->Frames().size() == frames.size());
  const auto left = std::ranges::max_element(frames, {}, &StereoFrame::left) - frames.begin();
  const auto right = std::ranges::min_element(frames, {}, &StereoFrame::right) - frames.begin();
  CHECK(frames[left].left > 0.3f && frames[right].right < -0.15f);
  CHECK(right - left > 800 && right - left < 1350);
  if (format == AudioFormat::Flac) {
    CHECK(left == 1024 && right == 2048);
    CHECK(frames[left].left == 0.5f && frames[right].right == -0.25f);
  }
  std::array<StereoFrame, 113> block;
  for (std::size_t i = 0; i < frames.size();) {
    const auto count = stream->Read(block);
    CHECK(count && *count == std::min(block.size(), frames.size() - i));
    for (auto sample : std::span{ block }.first(*count)) {
      for (auto other : { sample, memory->Frames()[i], buffered->Frames()[i] }) {
        CHECK(Near(other.left, frames[i].left) && Near(other.right, frames[i].right));
      }
      ++i;
    }
  }
  CHECK(stream->Read(block) == 0);
  for (const auto offset :
       std::array<std::size_t, 4>{ 0, static_cast<std::size_t>(left), static_cast<std::size_t>(right),
                                   static_cast<std::size_t>(left) }) {
    CHECK(stream->Seek(offset));
    CHECK(stream->Read(block) == block.size());
    CHECK(stream->Position() == offset + block.size());
    if (format != AudioFormat::Mp3) {
      CHECK(std::abs(block[0].left - frames[offset].left) < 0.02f);
      CHECK(std::abs(block[0].right - frames[offset].right) < 0.02f);
    }
  }
  auto workerFile = AudioStream::Open(path, limits);
  CHECK(workerFile);
  AudioMixer mixer;
  auto &voice = mixer.CreateBus().AddStream(std::move(*workerFile), 137);
  voice.Play();
  CHECK(voice.StartBackgroundDecoding());
  std::size_t position{};
  while (voice.Playing()) {
    WaitForAudio(voice);
    const auto count = std::min(block.size(), voice.ReadyFrames());
    CHECK(position + count <= frames.size());
    auto actual = std::span{ block }.first(count);
    mixer.Render(actual);
    for (const auto sample : actual) {
      CHECK(Near(sample.left, frames[position].left) && Near(sample.right, frames[position].right));
      ++position;
    }
  }
  CHECK(position == frames.size() && voice.UnderrunFrames() == 0 && voice.TakeCompletion());
  voice.StopBackgroundDecoding();

  // A playback step may skip beyond the actual end of a compressed stream.
  // Switching decoder ownership must still report one natural completion.
  for (const bool startWithWorker : { false, true }) {
    AudioMixer fast(loaded->SampleRate());
    auto file = AudioStream::Open(path, limits);
    CHECK(file);
    auto &fastVoice = fast.CreateBus().AddStream(std::move(*file), 2);
    fastVoice.Seek(frames.size() - 3);
    fastVoice.SetSpeed(64);
    fastVoice.Play();
    if (startWithWorker) {
      CHECK(fastVoice.StartBackgroundDecoding());
    }
    WaitForAudio(fastVoice);
    fast.Render(std::span{ block }.first(1));
    if (startWithWorker) {
      fastVoice.StopBackgroundDecoding();
    } else {
      CHECK(fastVoice.StartBackgroundDecoding());
    }
    WaitForAudio(fastVoice);
    CHECK(!fastVoice.Playing() && fastVoice.Position() == frames.size());
    CHECK(fastVoice.TakeCompletion() && !fastVoice.TakeCompletion());
    CHECK(fastVoice.UnderrunFrames() == 0);
  }

  const auto oversized = ImportAudio(bytes, { .maxFrames = 1024 });
  CHECK(!oversized && oversized.error().Code() == ErrorCode::LimitExceeded);
}

void Device() {
  using namespace std::chrono_literals;
  auto endpoints = AudioDevices();
  CHECK(endpoints && !endpoints->empty());
  auto output = AudioOutput::Open();
  if (!output) {
    std::cerr << output.error().Message() << '\n';
  }
  CHECK(output);
  auto moved = std::move(*output);
  const std::array<StereoFrame, 512> silence{};
  CHECK(moved.Write(silence) == silence.size());
  std::this_thread::sleep_for(200ms);
  CHECK(moved.Check() && moved.SilentFrames() > 0 && moved.Available() == 4096);
  CHECK(moved.Info().isDefault && !moved.Info().name.empty());
  const auto originalName = moved.Info().name;
  auto missing = moved.Reopen({ .device = "Dune nonexistent output test 2572c603" });
  CHECK(!missing && moved.Info().name == originalName && moved.Check());
  CHECK(moved.Reopen());
  CHECK(moved.Info().isDefault && moved.Check());
  const std::array<float, 512> zeros{};
  CHECK(moved.WriteInterleaved(zeros) == 256);
  const auto unique = [&](const AudioDeviceInfo &info) {
    return std::ranges::count(*endpoints, info.name, &AudioDeviceInfo::name) == 1;
  };
  if (unique(moved.Info())) {
    CHECK(moved.Reopen({ .device = originalName }));
    CHECK(moved.Info().name == originalName && moved.Check());
  }
  std::size_t alternatives{};
  for (const auto &info : *endpoints) {
    if (info.isDefault || !unique(info)) {
      continue;
    }
    ++alternatives;
    if (moved.Reopen({ .device = info.name })) {
      CHECK(!moved.Info().isDefault && moved.Info().name == info.name);
      CHECK(moved.Write(silence) == silence.size());
      std::this_thread::sleep_for(200ms);
      CHECK(moved.Check() && moved.Available() == 4096);
      std::cout << "Selected and verified a second output.\n";
      return;
    }
  }
  std::cout << "No additional output could be opened. Unique alternatives found " << alternatives << '\n';
}
} // namespace

int main(int argc, char **argv) {
  if (argc > 1 && std::string_view(argv[1]) == "--codecs") {
    ImportSilence("Silence.flac", 68);
    ImportSilence("Silence.mp3", 138);
    ImportPulse("Pulse.flac", AudioFormat::Flac, 68);
    ImportPulse("Pulse.mp3", AudioFormat::Mp3, 0);
    ImportPulse("Pulse.ogg", AudioFormat::Vorbis, 3879);
    ImportPulse("Pulse.opus", AudioFormat::Opus, 39);
    return 0;
  }
  if (argc > 1 && std::string_view(argv[1]) == "--device") {
    Device();
    return 0;
  }
  Playback();
  PlaybackTiming();
  Resampling();
  Routing();
  Effects();
  Spatial();
  Queues();
  Import();
  Surround();
  Background();
  ImportSilence("Silence.wav", 0);
}
