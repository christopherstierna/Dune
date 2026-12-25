#pragma once

#include "Pixels.hpp"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Geometry.hpp>

namespace dune::detail {
// Each wl_buffer has independent backing storage. The compositor owns a duplicate
// descriptor after submission and may read it even after this object is destroyed.
// Never write into a submitted mapping before its release callback.
class WaylandBuffer {
public:
  enum class Use { Blank, Writable };

  [[nodiscard]] static constexpr bool Fits(Size2u pixels) noexcept {
    constexpr auto maxPixels = static_cast<unsigned>(std::numeric_limits<std::int32_t>::max()) / 4;
    return pixels.x && pixels.y && pixels.x <= maxPixels / pixels.y;
  }

  WaylandBuffer(wl_shm *shm, Size2u pixels, Use use) {
    if (!Fits(pixels)) {
      throw std::length_error("Wayland framebuffer exceeds the signed wl_shm pool size");
    }

    const auto bytes = static_cast<std::int32_t>(4 * pixels.x * pixels.y);
    std::unique_ptr<std::FILE, decltype(&std::fclose)> file{ std::tmpfile(), &std::fclose };
    if (!file || ftruncate(fileno(file.get()), bytes) < 0) {
      throw std::runtime_error("Cannot allocate the Wayland shared-memory backing file");
    }
    const int fd = fileno(file.get());

    // Blank XRGB is opaque black in a zero-filled file. Only cursors and rendered
    // frames need writable mappings. Reserve its storage up front to avoid faults on a full disk.
    if (use == Use::Writable) {
      if (posix_fallocate(fd, 0, bytes) != 0) {
        throw std::runtime_error("Cannot reserve Wayland presentation storage");
      }
      void *mapping = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
      if (mapping == MAP_FAILED) {
        throw std::runtime_error("Cannot map Wayland presentation storage");
      }
      data.get_deleter().bytes = static_cast<std::size_t>(bytes);
      data.reset(static_cast<std::uint32_t *>(mapping));
    }

    std::unique_ptr<wl_shm_pool, decltype(&wl_shm_pool_destroy)> pool{ wl_shm_create_pool(shm, fd, bytes),
                                                                       &wl_shm_pool_destroy };
    if (!pool) {
      throw std::runtime_error("wl_shm_create_pool failed");
    }
    const auto format = use == Use::Blank ? WL_SHM_FORMAT_XRGB8888 : WL_SHM_FORMAT_ARGB8888;
    handle.reset(wl_shm_pool_create_buffer(pool.get(), 0, static_cast<int>(pixels.x),
                                           static_cast<int>(pixels.y), static_cast<int>(4 * pixels.x),
                                           format));
    if (!handle) {
      throw std::runtime_error("wl_shm_pool_create_buffer failed");
    }
    static const wl_buffer_listener callbacks{ .release = [](void *data, wl_buffer *) {
      static_cast<WaylandBuffer *>(data)->busy = false;
    } };
    if (wl_buffer_add_listener(handle.get(), &callbacks, this) < 0) {
      throw std::runtime_error("wl_buffer_add_listener failed");
    }
  }

  // The protocol listener keeps this address until the proxy is destroyed.
  WaylandBuffer(const WaylandBuffer &) = delete;
  WaylandBuffer &operator=(const WaylandBuffer &) = delete;

  [[nodiscard]] bool Busy() const noexcept {
    return busy;
  }

  void Write(std::span<const Color> pixels) {
    if (busy || !data || pixels.size() != data.get_deleter().bytes / 4) {
      throw std::logic_error("Invalid Wayland presentation buffer state");
    }
    for (std::size_t index = 0; index < pixels.size(); ++index) {
      auto pixel = PremultipliedArgb(pixels[index]);
      if constexpr (std::endian::native == std::endian::big) {
        pixel = std::byteswap(pixel);
      }
      data.get()[index] = pixel;
    }
  }

  // Icon data is read without a surface attachment or a release event.
  [[nodiscard]] wl_buffer *Handle() const noexcept {
    return handle.get();
  }

  void Submit(wl_surface *surface, Size2u logical) noexcept {
    busy = true;
    wl_surface_attach(surface, handle.get(), 0, 0);
    wl_surface_damage(surface, 0, 0, static_cast<int>(logical.x), static_cast<int>(logical.y));
    wl_surface_commit(surface);
  }

private:
  struct Unmap {
    std::size_t bytes{};
    void operator()(std::uint32_t *address) const noexcept {
      munmap(address, bytes);
    }
  };
  std::unique_ptr<std::uint32_t, Unmap> data{ nullptr, Unmap{} };
  std::unique_ptr<wl_buffer, decltype(&wl_buffer_destroy)> handle{ nullptr, &wl_buffer_destroy };
  bool busy{};
};
} // namespace dune::detail
