#include "../Source/Audio/WaveWriter.hpp"
#include "Check.hpp"

#include <chrono>
#include <cstring>
#include <type_traits>

#include <Dune/Core/File.hpp>

namespace {
using namespace dune;
static_assert(std::is_nothrow_move_constructible_v<AudioWriter> &&
              !std::is_copy_constructible_v<AudioWriter>);

struct Probe {
  unsigned writes{}, failAt{};
  bool seek{ true }, close{ true }, closed{};
};

struct Sink {
  Probe &state;
  std::size_t Write(std::span<const unsigned char> data) {
    return data.size() - (++state.writes == state.failAt ? 1 : 0);
  }
  bool Rewind() const {
    return state.seek;
  }
  bool Close() {
    CHECK(!state.closed);
    state.closed = true;
    return state.close;
  }
};

void Failures() {
  constexpr AudioWriterConfig config{ 48000, 1, WaveEncoding::Pcm24 };
  for (auto probe : { Probe{ .failAt = 1 }, Probe{ .failAt = 2 }, Probe{ .failAt = 3 }, Probe{ .failAt = 4 },
                      Probe{ .seek = false }, Probe{ .close = false } }) {
    audio_detail::WaveWriter<Sink> writer{ { probe }, config };
    auto status = writer.Header();
    if (status) {
      status = writer.Append(1, [](std::size_t) { return 1.f; });
    }
    if (status) {
      status = writer.Finalize();
    }
    CHECK(!status && status.error().Code() == ErrorCode::Io && probe.closed);
    CHECK(writer.Finalize().error().Code() == ErrorCode::InvalidState);
  }
  Probe probe;
  audio_detail::WaveWriter<Sink> writer{ { probe }, config };
  const auto max = audio_detail::FrameLimit(config);
  CHECK(max * 3 + 36 <= UINT32_MAX && (max + 1) * 3 + 36 + ((max + 1) & 1) > UINT32_MAX);
  CHECK(writer
            .Append(max + 1,
                    [](std::size_t) {
                      CHECK(false);
                      return 1.f;
                    })
            .error()
            .Code() == ErrorCode::LimitExceeded);
  CHECK(probe.writes == 0 && writer.Count() == 0);
}

unsigned Little(std::span<const std::byte> data, std::size_t start) {
  unsigned result{};
  for (unsigned i = 0; i < 4; ++i) {
    result |= std::to_integer<unsigned>(data[start + i]) << (8 * i);
  }
  return result;
}

void RoundTrip(const std::filesystem::path &path, const AudioBuffer &buffer, WaveEncoding encoding) {
  CHECK(SaveWav(buffer, path, encoding));
  const auto single = ReadBytes(path).value();
  CHECK(!std::memcmp(single.data(), "RIFF", 4) && Little(single, 4) == single.size() - 8);
  CHECK(!std::memcmp(single.data() + 8, "WAVEfmt ", 8));
  CHECK(Little(single, 24) == buffer.SampleRate());
  const auto sampleBytes = audio_detail::SampleBytes(encoding);
  const auto header = encoding == WaveEncoding::Float32 ? 56u : 44u;
  CHECK(Little(single, header - 4) == buffer.Frames().size() * 2 * sampleBytes);
  if (encoding == WaveEncoding::Float32) {
    CHECK(!std::memcmp(single.data() + 36, "fact", 4) && Little(single, 44) == buffer.Frames().size());
  }
  auto opened = AudioWriter::Open(path, { buffer.SampleRate(), 2, encoding });
  CHECK(opened);
  auto writer = std::move(*opened);
  CHECK(!writer.Finalize());
  CHECK(writer.Write(buffer.Frames().first(2)));
  CHECK(!writer.WriteInterleaved(std::array{ 1.f }));
  CHECK(!writer.WriteInterleaved(std::array{ .1f, std::numeric_limits<float>::infinity() }));
  CHECK(writer.FrameCount() == 2);
  CHECK(writer.Write(buffer.Frames().subspan(2)));
  CHECK(writer.FrameCount() == buffer.Frames().size() && writer.Finalize());
  CHECK(!writer.Finalize() && !writer.Write(buffer.Frames()));
  CHECK(ReadBytes(path).value() == single);
  auto copy = ImportAudio(path);
  CHECK(copy && copy->Frames().size() == buffer.Frames().size() && copy->SampleRate() == buffer.SampleRate());
  for (std::size_t i = 0; i < buffer.Frames().size(); ++i) {
    for (auto member : { &StereoFrame::left, &StereoFrame::right }) {
      auto expected = buffer.Frames()[i].*member;
      if (encoding != WaveEncoding::Float32) {
        expected = std::clamp(expected, -1.f, 1.f);
      }
      const float tolerance = encoding == WaveEncoding::Pcm16 ? 1.f / 32768 : 1.f / 8388608;
      CHECK(std::abs(copy->Frames()[i].*member - expected) <= tolerance);
    }
  }
}

void Layouts(const std::filesystem::path &path) {
  auto mono = AudioWriter::Open(path, { 48000, 1, WaveEncoding::Pcm24 });
  CHECK(mono && !mono->Write(std::array{ StereoFrame{} }));
  CHECK(mono->WriteInterleaved(std::array{ -1.f, 0.f, 1.f }) && mono->Finalize());
  const auto bytes = ReadBytes(path).value();
  CHECK(bytes.size() == 54 && Little(bytes, 40) == 9 && bytes.back() == std::byte{});
  CHECK(bytes[46] == std::byte{ 0x80 } && bytes[52] == std::byte{ 0x7f });
  const auto decodedMono = ImportAudio(path);
  CHECK(decodedMono && decodedMono->Frames().size() == 3);
  for (unsigned n = 3; n <= 8; ++n) {
    auto writer = AudioWriter::Open(path, { 48000, n, WaveEncoding::Pcm16 });
    std::array<float, 8> block{ .5f, .25f, -.5f, .125f, .75f, -.75f, .0625f, -.125f };
    CHECK(writer && writer->WriteInterleaved(std::span{ block }.first(n)) && writer->Finalize());
    auto reader = AudioStream::Open(path);
    CHECK(reader && reader->Channels() == n &&
          std::ranges::equal(reader->Layout(), StandardChannelLayout(n)));
    std::array<float, 8> out{};
    CHECK(reader->ReadInterleaved(std::span{ out }.first(n)).value() == 1);
    CHECK(std::equal(block.begin(), block.begin() + n, out.begin()));
  }
}
} // namespace

int main() {
  Failures();
  const auto path =
      std::filesystem::temp_directory_path() /
      ("DuneExport-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
  CHECK(!AudioWriter::Open({}) && !AudioWriter::Open(path, { 7999 }) &&
        !AudioWriter::Open(path, { 48000, 9 }));
  // Reject unknown encodings before touching a destination.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(!AudioWriter::Open(path, { 48000, 1, static_cast<WaveEncoding>(42) }));
  CHECK(!std::filesystem::exists(path));
  std::vector<StereoFrame> frames(8413);
  frames[0] = { -1.25f, 1.3f };
  frames[1] = { .3333f, -.3713f };
  frames.back() = { -.125f, .5f };
  const AudioBuffer buffer{ 44100, std::move(frames) };
  for (auto encoding : { WaveEncoding::Pcm16, WaveEncoding::Pcm24, WaveEncoding::Float32 }) {
    RoundTrip(path, buffer, encoding);
  }
  Layouts(path);
  CHECK(SupportsAudioEncoding(AudioFormat::Wave) && SupportsAudioEncoding(AudioFormat::Flac));
  CHECK(SaveAudio(buffer, path, AudioFormat::Flac));
  const auto flac = ImportAudio(path);
  if (!flac) {
    std::cerr << flac.error().Message() << '\n';
  }
  CHECK(flac && flac->Frames().size() == buffer.Frames().size() && flac->SampleRate() == 44100);
  CHECK(flac->Frames().front().left == -1 && flac->Frames().back().right == .5f);
  for (auto rate : { 8000u, 32000u, 48000u, 96000u, 192000u }) {
    const AudioBuffer shortClip{ rate, { { .25f, .125f }, { -.5f, .5f } } };
    CHECK(SaveAudio(shortClip, path, AudioFormat::Flac));
    const auto copy = ImportAudio(path);
    if (!copy) {
      std::cerr << rate << " Hz " << copy.error().Message() << '\n';
    }
    CHECK(copy && copy->Frames().size() == 2 && copy->Frames()[1].left == -.5f && copy->SampleRate() == rate);
  }
  for (auto format : { AudioFormat::Mp3, AudioFormat::Vorbis, AudioFormat::Opus }) {
    if (SupportsAudioEncoding(format)) {
      CHECK(SaveAudio(buffer.Resampled(48000), path, format));
      const auto bytes = ReadBytes(path);
      CHECK(bytes && bytes->size() > 32 && !std::memcmp(bytes->data(), "OggS", 4));
      auto decoded = ImportAudio(path);
      CHECK(decoded || decoded.error().Code() == ErrorCode::Unsupported);
    } else {
      auto before = ReadBytes(path).value();
      CHECK(SaveAudio(buffer, path, format).error().Code() == ErrorCode::Unsupported);
      CHECK(ReadBytes(path).value() == before);
    }
  }
  CHECK(std::filesystem::remove(path));
}
