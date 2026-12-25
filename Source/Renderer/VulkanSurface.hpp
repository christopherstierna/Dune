#pragma once

#include <memory>
#include <optional>
#include <vector>

#include <Dune/Core/Geometry.hpp>
#include <Dune/Window/Native.hpp>

#if defined(DUNE_RENDERER_X11)
#define VK_USE_PLATFORM_XLIB_KHR
#elif defined(DUNE_RENDERER_WAYLAND)
#define VK_USE_PLATFORM_WAYLAND_KHR
#elif defined(__APPLE__)
#define VK_USE_PLATFORM_METAL_EXT
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan.h>

#ifdef Status
#undef Status
#endif

namespace dune::detail::vk {
template <class T> T Info(VkStructureType type) {
  T value{};
  value.sType = type;
  return value;
}

// A released texture needs the device and instance but never the borrowed
// native window, layer or display. Only the renderer owns the surface.
struct Device {
  VkInstance instance{};
  VkPhysicalDevice physical{};
  VkDevice handle{};
  VkQueue queue{};
  unsigned family{};
  VkPhysicalDeviceProperties properties{};
  VkPhysicalDeviceMemoryProperties memory{};
  bool lost{};

  Device() = default;
  Device(const Device &) = delete;
  ~Device();
  void Check(VkResult result, const char *operation);
  void Open(VkSurfaceKHR surface);
};

#ifdef __APPLE__
std::shared_ptr<void> AttachMetalLayer(void *view);
void ResizeMetalLayer(void *layer, Size2u size);
#endif

struct Surface {
  std::shared_ptr<Device> device = std::make_shared<Device>();
  std::shared_ptr<void> layer;
  VkSurfaceKHR surface{};
  VkSwapchainKHR swapchain{};
  VkFormat format{};
  Size2u extent{};
  VkPresentModeKHR fast = VK_PRESENT_MODE_FIFO_KHR;
  bool vsync = true;
  bool dirty = true;
  std::vector<VkImage> images;
  std::vector<VkSemaphore> finished;
  unsigned index{};

  Surface() = default;
  Surface(const Surface &) = delete;
  ~Surface();
  void Open(const std::optional<NativeHandle> &host);
  void Resize(Size2u size);
  void Acquire(VkSemaphore available);
  void Copy(VkCommandBuffer commands, VkBuffer pixels);
  void Present();

private:
  void Release() noexcept;
};
} // namespace dune::detail::vk
