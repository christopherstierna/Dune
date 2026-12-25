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
template <class Failure> void CheckFallback(Failure failure, ErrorCode code) {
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
      [&](const RendererFallback &fallback, const std::string &warning) {
        CHECK(fallback.backend == attempts.front());
        CHECK(fallback.reason.Code() == code && fallback.reason.Message() == failure.what());
        warnings.push_back(warning);
      });
  CHECK(selected == Software);
  CHECK(attempts.size() == 2 && attempts.front() != Auto && attempts.front() != Software);
  CHECK(warnings.front().contains(failure.what()) && warnings.front().contains("Software"));
}
} // namespace

int main() {
  CheckFallback(std::runtime_error{ "Device unavailable" }, ErrorCode::Platform);
  CheckFallback(std::invalid_argument{ "Surface exceeds GPU texture limit" }, ErrorCode::InvalidArgument);
  CheckFallback(detail::UnsupportedBackend{ "No implementation" }, ErrorCode::Unsupported);

  const auto software = Renderer::ProbeBackend(Software);
  CHECK(software && software->requested == Software && software->backend == Software);
  CHECK(!software->windowAttached && !software->fallback);
  CHECK(!software->device.name && !software->device.vendor && !software->device.driverVersion);
  constexpr auto unknown = static_cast<RendererBackend>(42);
  const auto invalid = Renderer::ProbeBackend(unknown);
  CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);
  const auto empty = Renderer::TryCreate(Size2u{ 0, 1 }, Auto);
  CHECK(!empty && empty.error().Code() == ErrorCode::InvalidArgument);
#ifdef __APPLE__
  constexpr auto unavailable = Direct2D;
#else
  constexpr auto unavailable = Metal;
#endif
  const auto rejected = Renderer::TryCreate(Size2u{ 1, 1 }, unavailable);
  CHECK(!rejected && rejected.error().Code() == ErrorCode::Unsupported);
  CHECK(!rejected.error().Message().empty());
  const auto probe = Renderer::ProbeBackend(unavailable);
  CHECK(!probe && probe.error().Code() == ErrorCode::Unsupported);

  auto renderer = Renderer::TryCreate(Size2u{ 2, 2 }, Auto);
  CHECK(renderer);
  const auto diagnostics = renderer->Diagnostics();
  CHECK(diagnostics.requested == Auto && !diagnostics.windowAttached);
  CHECK(diagnostics.backend == renderer->GetCapabilities().backend);
  CHECK(diagnostics.fallback.has_value() == (diagnostics.backend == Software));
  Renderer moved = std::move(*renderer);
  CHECK(moved.Diagnostics().backend == diagnostics.backend);
  if (diagnostics.fallback) {
    CHECK(diagnostics.fallback->backend != Software && diagnostics.fallback->backend != Auto);
    CHECK(!diagnostics.fallback->reason.Message().empty());
  }

  const auto unexpectedWarning = [](const auto &, const auto &) { CHECK(false); };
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
        [](const auto &, const auto &) {});
    CHECK(false);
  } catch (const std::runtime_error &error) {
    CHECK(std::string_view{ error.what() } == "CPU");
  }
}
