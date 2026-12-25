#include <Dune/DataFormats.hpp>

int main() {
  using namespace dune;
  const auto settings = ParseDocument(DocumentFormat::Json, R"({"size":15})");
  if (!SupportsDocument(DocumentFormat::Json)) {
    return !settings && settings.error().Code() == ErrorCode::Unsupported ? 0 : 1;
  }
  return settings && WriteDocument(DocumentFormat::Json, *settings) ? 0 : 1;
}
