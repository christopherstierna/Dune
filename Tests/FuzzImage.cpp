#include <Dune/Renderer/Image.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *input, std::size_t count) {
  (void)dune::ImportImage(std::as_bytes(std::span{ input, count }),
                          { .encodedBytes = 1 << 20, .dimension = 512, .pixels = 512 * 512 });
  return 0;
}
