#include <cstddef>
#include <cstdint>
#include <span>

#include <Dune/Audio.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
  (void)dune::ImportAudio(std::as_bytes(std::span{ data, size }),
                          { .maxEncodedBytes = 1024 * 1024, .maxFrames = 65536 });
  return 0;
}
