#include <cstdlib>

#include <Dune/DataFormats.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *input, std::size_t count) {
  using namespace dune;
  const std::string_view text{ reinterpret_cast<const char *>(input), count };
  const DocumentLimits limits{ .bytes = 4096, .depth = 24, .values = 256 };
  for (auto format : { DocumentFormat::Json, DocumentFormat::Yaml, DocumentFormat::Toml }) {
    if (auto parsed = ParseDocument(format, text, limits)) {
      if (auto written = WriteDocument(format, *parsed, 2, limits)) {
        auto check = ParseDocument(format, *written, limits);
        if (!check || WriteDocument(format, *check, 2, limits).value() != *written) {
          std::abort();
        }
      }
    }
  }
  for (auto delimiter : { Delimiter::Comma, Delimiter::Tab }) {
    TableOptions options{ .delimiter = delimiter,
                          .allowUnevenRows = true,
                          .fieldBytes = 128,
                          .recordBytes = 256,
                          .columns = 16,
                          .bytes = 4096,
                          .records = 128 };
    if (auto table = ParseTable(text, options)) {
      if (auto written = WriteTable(*table, options)) {
        if (ParseTable(*written, options) != *table) {
          std::abort();
        }
      }
    }
    TableReader reader{ options };
    TableSink sink = [](TableRow, bool) {};
    const auto middle = count / 2;
    if (reader.Feed(text.substr(0, middle), sink) && reader.Feed(text.substr(middle), sink)) {
      (void)reader.Finish(sink);
    }
  }
  return 0;
}
