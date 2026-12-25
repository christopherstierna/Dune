#include "WaveWriter.hpp"

#include <fstream>

namespace dune {
namespace {
struct FileSink {
  std::ofstream file;
  std::size_t Write(std::span<const unsigned char> data) {
    file.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
    return file ? data.size() : 0;
  }
  bool Rewind() {
    return static_cast<bool>(file.seekp(0));
  }
  bool Close() {
    file.close();
    return static_cast<bool>(file);
  }
};
} // namespace

struct AudioWriter::State : audio_detail::WaveWriter<FileSink> {
  using WaveWriter::WaveWriter;
};

AudioWriter::AudioWriter(std::unique_ptr<State> state) : state(std::move(state)) {}
AudioWriter::AudioWriter(AudioWriter &&) noexcept = default;
AudioWriter &AudioWriter::operator=(AudioWriter &&) noexcept = default;
AudioWriter::~AudioWriter() = default;

std::expected<AudioWriter, Error> AudioWriter::Open(const std::filesystem::path &path,
                                                    AudioWriterConfig config) {
  if (!audio_detail::ValidPath(path) || !audio_detail::Valid(config)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Invalid WAVE path, rate, channel count or encoding" });
  }
  std::ofstream file(path, std::ios::binary);
  if (!file) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot open WAVE file for writing" });
  }
  auto state = std::make_unique<State>(FileSink{ std::move(file) }, config);
  if (auto result = state->Header(); !result) {
    return std::unexpected(result.error());
  }
  return AudioWriter{ std::move(state) };
}

std::expected<void, Error> AudioWriter::Finalize() {
  return state->Finalize();
}

std::uint64_t AudioWriter::FrameCount() const noexcept {
  return state->Count();
}

std::expected<void, Error> AudioWriter::Write(std::span<const StereoFrame> frames) {
  if (state->Channels() != 2) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Stereo frames require a two-channel writer" });
  }
  return state->Append(frames.size(),
                       [&](std::size_t i) { return i % 2 == 0 ? frames[i / 2].left : frames[i / 2].right; });
}

std::expected<void, Error> AudioWriter::WriteInterleaved(std::span<const float> samples) {
  if (samples.size() % state->Channels()) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Incomplete interleaved audio frame" });
  }
  return state->Append(samples.size() / state->Channels(), [&](std::size_t i) { return samples[i]; });
}

std::expected<void, Error> SaveWav(const AudioBuffer &buffer, const std::filesystem::path &path,
                                   WaveEncoding encoding) {
  const AudioWriterConfig config{ buffer.SampleRate(), 2, encoding };
  if (buffer.Frames().empty() || !audio_detail::Valid(config)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid WAVE encoding or empty clip" });
  }
  if (buffer.Frames().size() > audio_detail::FrameLimit(config)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "WAVE output exceeds RIFF size limit" });
  }
  auto writer = AudioWriter::Open(path, config);
  if (!writer) {
    return std::unexpected(writer.error());
  }
  if (auto result = writer->Write(buffer.Frames()); !result) {
    return result;
  }
  return writer->Finalize();
}
} // namespace dune
