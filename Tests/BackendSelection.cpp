#include "../Source/Renderer/BackendSelection.hpp"

#include "Check.hpp"

#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dune;
using enum RendererBackend;

// Exercise the retry policy even on hosts where the native GPU always works.
template <class Failure> void CheckFallback(Failure failure) {
  std::vector<RendererBackend> attempts;
  std::vector<std::string> warnings;
  const auto selected = detail::SelectBackend(
      Auto,
      [&](RendererBackend backend) {
        attempts.push_back(backend);
        if (backend == Software) {
          CHECK(warnings.size() == 1);
          return backend;
        }
        throw failure;
      },
      [&](const std::string &warning) { warnings.push_back(warning); });
  CHECK(selected == Software);
  CHECK(attempts.size() == 2 && attempts.front() != Auto && attempts.front() != Software);
  CHECK(warnings.front().contains(failure.what()) && warnings.front().contains("Software"));
}
} // namespace

int main() {
  CheckFallback(std::runtime_error{ "Device unavailable" });
  CheckFallback(std::invalid_argument{ "Surface exceeds GPU texture limit" });

  const auto unexpectedWarning = [](const auto &) { CHECK(false); };
  const auto chosen =
      detail::SelectBackend(Auto, [](RendererBackend backend) { return backend; }, unexpectedWarning);
  CHECK(chosen != Auto && chosen != Software);
  try {
    detail::SelectBackend(
        chosen, [](RendererBackend) { throw std::runtime_error{ "Explicit" }; }, unexpectedWarning);
    CHECK(false);
  } catch (const std::runtime_error &) {
  }
  try {
    detail::SelectBackend(Auto, [](RendererBackend) { throw std::bad_alloc{}; }, unexpectedWarning);
    CHECK(false);
  } catch (const std::bad_alloc &) {
  }
  try {
    detail::SelectBackend(
        Auto,
        [](RendererBackend backend) { throw std::runtime_error{ backend == Software ? "CPU" : "GPU" }; },
        [](const auto &) {});
    CHECK(false);
  } catch (const std::runtime_error &error) {
    CHECK(std::string_view{ error.what() } == "CPU");
  }
}
