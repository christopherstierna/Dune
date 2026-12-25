#pragma once

#include <fstream>

#include <Dune/Audio/Import.hpp>

namespace dune::audio_detail {
struct EncodedSource {
  std::ifstream file;
  std::span<const std::byte> memory;
  std::size_t length{};
  bool ReadAt(std::size_t offset, std::span<std::byte> data) noexcept;
};

struct OggInfo {
  AudioFormat format{};
  unsigned rate{};
  unsigned channels{};
};

struct OggDecoder {
  virtual ~OggDecoder() = default;
  virtual std::expected<std::size_t, Error> Read(float *target, std::size_t frames) = 0;
  virtual bool Seek(std::uint64_t frame) = 0;
  std::uint64_t total{};
};

std::expected<OggInfo, Error> InspectOgg(EncodedSource &input, std::size_t metadataLimit);
// A null decoder means the optional package is unavailable. The platform may
// still be able to handle a validated stream using its native codec.
std::expected<std::unique_ptr<OggDecoder>, Error> OpenOgg(EncodedSource &input, OggInfo info);
} // namespace dune::audio_detail
