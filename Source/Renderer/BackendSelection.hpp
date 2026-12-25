#pragma once

#include <stdexcept>
#include <string>

#include <Dune/Renderer.hpp>

namespace dune::detail {
struct UnsupportedBackend : std::runtime_error {
  using std::runtime_error::runtime_error;
};

template <class Create> std::expected<Renderer, Error> TryInitialize(Create create) {
  try {
    return create();
  } catch (const UnsupportedBackend &error) {
    return std::unexpected(Error{ ErrorCode::Unsupported, error.what() });
  } catch (const std::runtime_error &error) {
    return std::unexpected(Error{ ErrorCode::Platform, error.what() });
  } catch (const std::invalid_argument &error) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, error.what() });
  }
}

// Validate caller arguments before selection. Each attempt owns its entire context,
// so a failed GPU and its presentation resources are gone before the software retry.
template <class Create, class Warn> auto SelectBackend(RendererBackend requested, Create create, Warn warn) {
  if (requested != RendererBackend::Auto) {
    return create(requested);
  }
#if defined(__APPLE__)
  constexpr auto preferred = RendererBackend::Metal;
  constexpr auto name = "Metal";
#elif defined(_WIN32)
  constexpr auto preferred = RendererBackend::Direct2D;
  constexpr auto name = "Direct2D";
#else
  constexpr auto preferred = RendererBackend::Vulkan;
  constexpr auto name = "Vulkan";
#endif
  const auto fallback = [&](ErrorCode code, const std::exception &error) {
    warn(RendererFallback{ preferred, Error{ code, error.what() } },
         std::string{ "Dune could not initialize " } + name + " (" + error.what() + "). Trying Software.");
  };
  try {
    return create(preferred);
  } catch (const UnsupportedBackend &error) {
    fallback(ErrorCode::Unsupported, error);
  } catch (const std::runtime_error &error) {
    fallback(ErrorCode::Platform, error);
  } catch (const std::invalid_argument &error) {
    // The device may reject the target size or the built-in shader.
    fallback(ErrorCode::InvalidArgument, error);
  }
  return create(RendererBackend::Software);
}
} // namespace dune::detail
