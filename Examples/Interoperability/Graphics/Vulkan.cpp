#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define VK_USE_PLATFORM_WIN32_KHR
#elif defined(__APPLE__)
#define VK_USE_PLATFORM_METAL_EXT
#elif defined(DUNE_EXAMPLE_WAYLAND)
#define VK_USE_PLATFORM_WAYLAND_KHR
#else
#define VK_USE_PLATFORM_XLIB_KHR
#endif

#include "Loop.hpp"

#include <algorithm>
#include <memory>
#ifdef __APPLE__
namespace examples {
std::shared_ptr<void> AttachLayer(dune::AppKitHandle native);
void ResizeLayer(void *layer, dune::Size2u size);
} // namespace examples
#endif
#include <vulkan/vulkan.hpp>

namespace {
#if defined(VK_USE_PLATFORM_WIN32_KHR)
constexpr auto surfaceName = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
#elif defined(VK_USE_PLATFORM_METAL_EXT)
constexpr auto surfaceName = VK_EXT_METAL_SURFACE_EXTENSION_NAME;
#elif defined(VK_USE_PLATFORM_WAYLAND_KHR)
constexpr auto surfaceName = VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME;
#else
constexpr auto surfaceName = VK_KHR_XLIB_SURFACE_EXTENSION_NAME;
#endif

vk::UniqueInstance Instance() {
  std::vector<const char *> required{ VK_KHR_SURFACE_EXTENSION_NAME, surfaceName };
  vk::InstanceCreateInfo info;
#if defined(VK_USE_PLATFORM_METAL_EXT) && defined(VK_KHR_portability_enumeration)
  for (const auto &extension : vk::enumerateInstanceExtensionProperties()) {
    if (std::string_view(extension.extensionName.data()) == VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) {
      required.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
      info.flags = vk::InstanceCreateFlagBits::eEnumeratePortabilityKHR;
    }
  }
#endif
  info.setPEnabledExtensionNames(required);
  return vk::createInstanceUnique(info);
}

// All handles come from the public Dune Window API. The application owns the
// Vulkan surface and must release it while the Dune window is still alive.
struct Host {
#ifdef VK_USE_PLATFORM_METAL_EXT
  std::shared_ptr<void> layer;
#endif
  vk::UniqueSurfaceKHR Open(vk::Instance instance, dune::NativeHandle handle) {
#ifdef VK_USE_PLATFORM_XLIB_KHR
    const auto host = std::get<dune::X11Handle>(handle);
    return instance.createXlibSurfaceKHRUnique({ {}, host.display, host.window });
#elif defined(VK_USE_PLATFORM_WAYLAND_KHR)
    const auto host = std::get<dune::WaylandHandle>(handle);
    return instance.createWaylandSurfaceKHRUnique({ {}, host.display, host.surface });
#elif defined(VK_USE_PLATFORM_WIN32_KHR)
    const auto host = std::get<dune::Win32Handle>(handle);
    return instance.createWin32SurfaceKHRUnique({ {}, GetModuleHandleW(nullptr), host.window });
#else
    layer = examples::AttachLayer(std::get<dune::AppKitHandle>(handle));
    vk::MetalSurfaceCreateInfoEXT create;
    create.pLayer = layer.get();
    return instance.createMetalSurfaceEXTUnique(create);
#endif
  }

  void Resize(dune::Size2u size) {
#ifdef VK_USE_PLATFORM_METAL_EXT
    examples::ResizeLayer(layer.get(), size);
#else
    (void)size;
#endif
  }
};

struct Adapter {
  vk::PhysicalDevice gpu;
  unsigned family;
  vk::UniqueDevice device;
};

Adapter Select(vk::Instance instance, vk::SurfaceKHR surface) {
  for (auto gpu : instance.enumeratePhysicalDevices()) {
    std::vector<const char *> extensions{ VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    for (const auto &extension : gpu.enumerateDeviceExtensionProperties()) {
      if (std::string_view(extension.extensionName.data()) == "VK_KHR_portability_subset") {
        extensions.push_back("VK_KHR_portability_subset");
      }
    }
    const auto families = gpu.getQueueFamilyProperties();
    for (unsigned index = 0; index < families.size(); ++index) {
      if ((families[index].queueFlags & vk::QueueFlagBits::eGraphics) &&
          gpu.getSurfaceSupportKHR(index, surface)) {
        const float priority = 1;
        const vk::DeviceQueueCreateInfo queue{ {}, index, 1, &priority };
        vk::DeviceCreateInfo info{};
        info.setQueueCreateInfos(queue).setPEnabledExtensionNames(extensions);
        return { gpu, index, gpu.createDeviceUnique(info) };
      }
    }
  }
  throw std::runtime_error("No Vulkan graphics and presentation queue");
}

struct Display {
  vk::UniqueSwapchainKHR chain;
  std::vector<vk::Image> images;
  std::vector<vk::UniqueSemaphore> ready;
  dune::Size2u extent{};

  void Resize(const Adapter &adapter, vk::SurfaceKHR surface, dune::Size2u size) {
    auto caps = adapter.gpu.getSurfaceCapabilitiesKHR(surface);
    if (!(caps.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst)) {
      throw std::runtime_error("This example needs a swapchain with transfer destination support");
    }
    auto formats = adapter.gpu.getSurfaceFormatsKHR(surface);
    if (formats.empty()) {
      throw std::runtime_error("No surface formats");
    }
    vk::SwapchainCreateInfoKHR create;
    create.surface = surface;
    create.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount) {
      create.minImageCount = std::min(create.minImageCount, caps.maxImageCount);
    }
    create.imageExtent =
        caps.currentExtent.width == UINT32_MAX
            ? vk::Extent2D{ std::clamp(size.x, caps.minImageExtent.width, caps.maxImageExtent.width),
                            std::clamp(size.y, caps.minImageExtent.height, caps.maxImageExtent.height) }
            : caps.currentExtent;
    create.imageArrayLayers = 1;
    create.imageFormat = formats.front().format == vk::Format::eUndefined ? vk::Format::eB8G8R8A8Unorm
                                                                          : formats.front().format;
    create.imageColorSpace = formats.front().colorSpace;
    create.imageUsage = vk::ImageUsageFlagBits::eTransferDst;
    create.preTransform = caps.currentTransform;
    for (auto alpha :
         { vk::CompositeAlphaFlagBitsKHR::eOpaque, vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
           vk::CompositeAlphaFlagBitsKHR::ePostMultiplied, vk::CompositeAlphaFlagBitsKHR::eInherit }) {
      if (caps.supportedCompositeAlpha & alpha) {
        create.compositeAlpha = alpha;
        break;
      }
    }
    create.presentMode = vk::PresentModeKHR::eFifo;
    create.clipped = true;
    create.oldSwapchain = chain.get();
    chain = adapter.device->createSwapchainKHRUnique(create);
    images = adapter.device->getSwapchainImagesKHR(*chain);
    ready.clear();
    for (std::size_t i = 0; i < images.size(); ++i) {
      ready.push_back(adapter.device->createSemaphoreUnique({}));
    }
    extent = size;
  }
};

void Clear(vk::CommandBuffer commands, vk::Image image, const std::array<float, 4> &color) {
  vk::ImageMemoryBarrier barrier;
  barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange = vk::ImageSubresourceRange{ vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1 };
  barrier.oldLayout = vk::ImageLayout::eUndefined;
  barrier.newLayout = vk::ImageLayout::eTransferDstOptimal;
  barrier.dstAccessMask = vk::AccessFlagBits::eTransferWrite;
  constexpr auto transfer = vk::PipelineStageFlagBits::eTransfer;
  commands.begin({ vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
  commands.pipelineBarrier(transfer, transfer, {}, {}, {}, barrier);
  commands.clearColorImage(image, barrier.newLayout, vk::ClearColorValue{ color }, barrier.subresourceRange);
  barrier.oldLayout = barrier.newLayout;
  barrier.newLayout = vk::ImageLayout::ePresentSrcKHR;
  barrier.srcAccessMask = barrier.dstAccessMask;
  barrier.dstAccessMask = {};
  commands.pipelineBarrier(transfer, vk::PipelineStageFlagBits::eBottomOfPipe, {}, {}, {}, barrier);
  commands.end();
}

void Demo(int argc, char **argv) {
  dune::Window window{ "Native Vulkan", 640, 360 };
  auto instance = Instance();
  Host host;
  auto surface = host.Open(*instance, window.Handle());
  auto adapter = Select(*instance, *surface);
  auto &device = *adapter.device;
  const auto queue = device.getQueue(adapter.family, 0);
  auto pool = device.createCommandPoolUnique({ {}, adapter.family });
  const auto commands = device.allocateCommandBuffers({ *pool, vk::CommandBufferLevel::ePrimary, 1 }).front();
  auto available = device.createSemaphoreUnique({});
  Display display;
  examples::Run(window, argc, argv, [&](dune::Size2u size, const auto &color) {
    if (size != display.extent) {
      host.Resize(size);
      display.Resize(adapter, *surface, size);
    }
    try {
      const auto image = device.acquireNextImageKHR(*display.chain, 1000000000, *available);
      if (image.result != vk::Result::eSuccess && image.result != vk::Result::eSuboptimalKHR) {
        throw std::runtime_error("Vulkan image acquisition timed out");
      }
      device.resetCommandPool(*pool);
      Clear(commands, display.images[image.value], color);
      const vk::PipelineStageFlags stage = vk::PipelineStageFlagBits::eTransfer;
      const auto ready = *display.ready[image.value];
      vk::SubmitInfo submit;
      submit.setCommandBuffers(commands)
          .setWaitSemaphores(*available)
          .setWaitDstStageMask(stage)
          .setSignalSemaphores(ready);
      queue.submit(submit);
      vk::PresentInfoKHR present;
      present.setWaitSemaphores(ready).setSwapchains(*display.chain).setImageIndices(image.value);
      if (queue.presentKHR(present) == vk::Result::eSuboptimalKHR ||
          image.result == vk::Result::eSuboptimalKHR) {
        display.extent = {};
      }
    } catch (const vk::OutOfDateKHRError &) {
      display.extent = {};
    } catch (...) {
      device.waitIdle();
      throw;
    }
    // A single frame in flight keeps the example small. Production code
    // should fence per-frame resources and avoid waiting for every queue.
    device.waitIdle();
  });
}
} // namespace

int main(int argc, char **argv) try { Demo(argc, argv); } catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
