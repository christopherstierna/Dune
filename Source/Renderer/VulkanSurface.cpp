#include "VulkanSurface.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>

namespace dune::detail::vk {
namespace {
template <class T, class Query> std::vector<T> Enumerate(Device &device, Query query) {
  for (;;) {
    std::uint32_t count{};
    device.Check(query(&count, nullptr), "query count");
    std::vector<T> values(count);
    if (!count) {
      return values;
    }
    const auto result = query(&count, values.data());
    if (result != VK_INCOMPLETE) {
      device.Check(result, "enumerate");
      values.resize(count);
      return values;
    }
  }
}

bool Has(const std::vector<VkExtensionProperties> &properties, std::string_view name) {
  return std::ranges::any_of(properties,
                             [&](const auto &property) { return property.extensionName == name; });
}

bool Usable(const VkPhysicalDeviceProperties &gpu) {
  const auto &limits = gpu.limits;
  return gpu.apiVersion >= VK_API_VERSION_1_1 && gpu.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU &&
         limits.maxPerStageDescriptorStorageBuffers >= 10 && limits.maxDescriptorSetStorageBuffers >= 10 &&
         limits.maxComputeWorkGroupInvocations >= 64 && limits.maxComputeWorkGroupSize[0] >= 8 &&
         limits.maxComputeWorkGroupSize[1] >= 8 && limits.maxComputeWorkGroupCount[2] >= 21;
}

#ifdef VK_USE_PLATFORM_XLIB_KHR
constexpr auto surfaceName = VK_KHR_XLIB_SURFACE_EXTENSION_NAME;
#elif defined(VK_USE_PLATFORM_WAYLAND_KHR)
constexpr auto surfaceName = VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME;
#elif defined(VK_USE_PLATFORM_METAL_EXT)
constexpr auto surfaceName = VK_EXT_METAL_SURFACE_EXTENSION_NAME;
#elif defined(VK_USE_PLATFORM_WIN32_KHR)
constexpr auto surfaceName = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
#endif
} // namespace

Device::~Device() {
  if (handle) {
    vkDestroyDevice(handle, nullptr);
  }
  if (instance) {
    vkDestroyInstance(instance, nullptr);
  }
}

void Device::Check(VkResult result, const char *operation) {
  if (result != VK_SUCCESS) {
    lost |= result == VK_ERROR_DEVICE_LOST || result == VK_ERROR_SURFACE_LOST_KHR;
    throw std::runtime_error(std::string("Vulkan ") + operation + " failed (" + std::to_string(result) +
                             (lost ? "), recreate the renderer" : ")"));
  }
}

void Device::Open(VkSurfaceKHR surface) {
  auto devices = Enumerate<VkPhysicalDevice>(*this, [&](auto *count, VkPhysicalDevice *values) {
    return vkEnumeratePhysicalDevices(instance, count, values);
  });
  for (auto gpu : devices) {
    vkGetPhysicalDeviceProperties(gpu, &properties);
    if (!Usable(properties)) {
      continue;
    }
    const auto extensions =
        Enumerate<VkExtensionProperties>(*this, [&](auto *count, VkExtensionProperties *values) {
          return vkEnumerateDeviceExtensionProperties(gpu, nullptr, count, values);
        });
    std::vector<const char *> required;
    if (surface) {
      if (!Has(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        continue;
      }
      required.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    if (Has(extensions, "VK_KHR_portability_subset")) {
      required.push_back("VK_KHR_portability_subset");
    }
    unsigned count{};
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
    for (unsigned i = 0; i < count; ++i) {
      if (!(families[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
        continue;
      }
      if (surface) {
        VkBool32 supported{};
        Check(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &supported), "surface support");
        if (!supported) {
          continue;
        }
      }
      const float priority = 1;
      auto queueInfo = Info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
      queueInfo.queueCount = 1;
      queueInfo.queueFamilyIndex = i;
      queueInfo.pQueuePriorities = &priority;
      auto create = Info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
      create.queueCreateInfoCount = 1;
      create.pQueueCreateInfos = &queueInfo;
      create.enabledExtensionCount = static_cast<unsigned>(required.size());
      create.ppEnabledExtensionNames = required.data();
      Check(vkCreateDevice(gpu, &create, nullptr, &handle), "create device");
      family = i;
      physical = gpu;
      vkGetDeviceQueue(handle, i, 0, &queue);
      vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
      return;
    }
  }
  throw std::runtime_error("No Vulkan 1.1 GPU with ten compute storage bindings and a compatible queue");
}

void Surface::Open(const std::optional<NativeHandle> &host) {
  auto application = Info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
  application.apiVersion = VK_API_VERSION_1_1;
  application.pApplicationName = "Dune";
  auto info = Info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
  info.pApplicationInfo = &application;
  std::vector<const char *> required;
  if (host) {
    required = { VK_KHR_SURFACE_EXTENSION_NAME, surfaceName };
  }
#if defined(__APPLE__) && defined(VK_KHR_portability_enumeration)
  const auto extensions =
      Enumerate<VkExtensionProperties>(*device, [](auto *count, VkExtensionProperties *values) {
        return vkEnumerateInstanceExtensionProperties(nullptr, count, values);
      });
  if (Has(extensions, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
    info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    required.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
  }
#endif
  info.ppEnabledExtensionNames = required.data();
  info.enabledExtensionCount = static_cast<unsigned>(required.size());
  device->Check(vkCreateInstance(&info, nullptr, &device->instance), "create instance");
  if (host) {
    const auto instance = device->instance;
#if defined(VK_USE_PLATFORM_XLIB_KHR)
    const auto window = std::get<X11Handle>(*host);
    auto create = Info<VkXlibSurfaceCreateInfoKHR>(VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR);
    create.dpy = window.display;
    create.window = window.window;
    const auto result = vkCreateXlibSurfaceKHR(instance, &create, nullptr, &surface);
#elif defined(VK_USE_PLATFORM_WAYLAND_KHR)
    const auto window = std::get<WaylandHandle>(*host);
    auto create = Info<VkWaylandSurfaceCreateInfoKHR>(VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR);
    create.display = window.display;
    create.surface = window.surface;
    const auto result = vkCreateWaylandSurfaceKHR(instance, &create, nullptr, &surface);
#elif defined(VK_USE_PLATFORM_METAL_EXT)
    layer = AttachMetalLayer(std::get<AppKitHandle>(*host).view);
    auto create = Info<VkMetalSurfaceCreateInfoEXT>(VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT);
    create.pLayer = static_cast<CAMetalLayer *>(layer.get());
    const auto function = reinterpret_cast<PFN_vkCreateMetalSurfaceEXT>(
        vkGetInstanceProcAddr(instance, "vkCreateMetalSurfaceEXT"));
    if (!function) {
      throw std::runtime_error("No Vulkan Metal surface extension");
    }
    const auto result = function(instance, &create, nullptr, &surface);
#elif defined(VK_USE_PLATFORM_WIN32_KHR)
    auto create = Info<VkWin32SurfaceCreateInfoKHR>(VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR);
    create.hwnd = std::get<Win32Handle>(*host).window;
    create.hinstance = GetModuleHandleW(nullptr);
    const auto result = vkCreateWin32SurfaceKHR(instance, &create, nullptr, &surface);
#endif
    device->Check(result, "create native surface");
  }
  device->Open(surface);
  if (surface) {
    auto modes = Enumerate<VkPresentModeKHR>(*device, [&](auto *count, VkPresentModeKHR *values) {
      return vkGetPhysicalDeviceSurfacePresentModesKHR(device->physical, surface, count, values);
    });
    // Mailbox still waits for the display. Advertise disabling vsync only
    // when the surface explicitly supports immediate presentation.
    if (std::ranges::find(modes, VK_PRESENT_MODE_IMMEDIATE_KHR) != modes.end()) {
      fast = VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
  }
}

void Surface::Release() noexcept {
  for (auto semaphore : finished) {
    if (semaphore) {
      vkDestroySemaphore(device->handle, semaphore, nullptr);
    }
  }
  finished.clear();
  images.clear();
  if (swapchain) {
    vkDestroySwapchainKHR(device->handle, swapchain, nullptr);
    swapchain = {};
  }
}

Surface::~Surface() {
  if (device->handle) {
    vkDeviceWaitIdle(device->handle);
    Release();
  }
  if (surface) {
    vkDestroySurfaceKHR(device->instance, surface, nullptr);
  }
}

void Surface::Resize(Size2u size) {
  if (!dirty && extent == size) {
    return;
  }
  dirty = true;
  const auto gpu = device->physical;
  if (swapchain) {
    device->Check(vkDeviceWaitIdle(device->handle), "retire swapchain");
    Release();
  }
#ifdef VK_USE_PLATFORM_METAL_EXT
  ResizeMetalLayer(layer.get(), size);
#endif
  VkSurfaceCapabilitiesKHR caps{};
  device->Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps), "surface capabilities");
  if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
    throw std::runtime_error("Vulkan surface cannot accept transfer destinations");
  }
  const auto available = caps.currentExtent;
  if ((available.width != UINT32_MAX && (available.width != size.x || available.height != size.y)) ||
      size.x < caps.minImageExtent.width || size.y < caps.minImageExtent.height ||
      size.x > caps.maxImageExtent.width || size.y > caps.maxImageExtent.height) {
    throw std::runtime_error("Vulkan framebuffer changed, pump events and redraw");
  }
  const auto formats = Enumerate<VkSurfaceFormatKHR>(*device, [&](auto *count, VkSurfaceFormatKHR *values) {
    return vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, count, values);
  });
  const auto selected = std::ranges::find_if(formats, [](const VkSurfaceFormatKHR &entry) {
    return entry.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
           (entry.format == VK_FORMAT_B8G8R8A8_UNORM || entry.format == VK_FORMAT_R8G8B8A8_UNORM ||
            entry.format == VK_FORMAT_B8G8R8A8_SRGB || entry.format == VK_FORMAT_R8G8B8A8_SRGB ||
            entry.format == VK_FORMAT_UNDEFINED);
  });
  if (selected == formats.end()) {
    throw std::runtime_error("No compatible Vulkan RGBA8 or BGRA8 presentation format");
  }
  format = selected->format == VK_FORMAT_UNDEFINED ? VK_FORMAT_B8G8R8A8_UNORM : selected->format;
  auto create = Info<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
  create.surface = surface;
  create.minImageCount = caps.minImageCount + 1;
  if (caps.maxImageCount) {
    create.minImageCount = std::min(create.minImageCount, caps.maxImageCount);
  }
  create.imageFormat = format;
  create.imageColorSpace = selected->colorSpace;
  create.imageExtent = { size.x, size.y };
  create.imageArrayLayers = 1;
  create.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  create.preTransform = caps.currentTransform;
  for (auto mode : { VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                     VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR }) {
    if (caps.supportedCompositeAlpha & mode) {
      create.compositeAlpha = mode;
      break;
    }
  }
  if (!create.compositeAlpha) {
    throw std::runtime_error("Incompatible Vulkan presentation alpha mode");
  }
  create.presentMode = vsync ? VK_PRESENT_MODE_FIFO_KHR : fast;
  create.clipped = VK_TRUE;
  device->Check(vkCreateSwapchainKHR(device->handle, &create, nullptr, &swapchain), "create swapchain");
  images = Enumerate<VkImage>(*device, [&](auto *count, VkImage *values) {
    return vkGetSwapchainImagesKHR(device->handle, swapchain, count, values);
  });
  // Wait semaphores in presentation belong to the swapchain image, not
  // a CPU frame slot. Reacquiring that image permits reuse.
  finished.resize(images.size());
  const auto semaphore = Info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
  for (auto &value : finished) {
    device->Check(vkCreateSemaphore(device->handle, &semaphore, nullptr, &value), "create present semaphore");
  }
  extent = size;
  dirty = false;
}

void Surface::Acquire(VkSemaphore available) {
  const auto result =
      vkAcquireNextImageKHR(device->handle, swapchain, 1000000000, available, VK_NULL_HANDLE, &index);
  if (result == VK_SUBOPTIMAL_KHR) {
    dirty = true;
  } else {
    dirty |= result == VK_ERROR_OUT_OF_DATE_KHR;
    device->Check(result, "acquire image");
  }
}

void Surface::Copy(VkCommandBuffer commands, VkBuffer pixels) {
  auto barrier = Info<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = images[index];
  barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
  barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                       nullptr, 0, nullptr, 1, &barrier);
  VkBufferImageCopy copy{};
  copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
  copy.imageExtent = { extent.x, extent.y, 1 };
  vkCmdCopyBufferToImage(commands, pixels, images[index], barrier.newLayout, 1, &copy);
  barrier.oldLayout = barrier.newLayout;
  barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barrier.dstAccessMask = 0;
  vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                       nullptr, 0, nullptr, 1, &barrier);
}

void Surface::Present() {
  auto present = Info<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
  present.waitSemaphoreCount = 1;
  present.pWaitSemaphores = &finished[index];
  present.swapchainCount = 1;
  present.pSwapchains = &swapchain;
  present.pImageIndices = &index;
  const auto result = vkQueuePresentKHR(device->queue, &present);
  if (result == VK_SUBOPTIMAL_KHR) {
    dirty = true;
  } else {
    dirty |= result == VK_ERROR_OUT_OF_DATE_KHR;
    device->Check(result, "present");
  }
}
} // namespace dune::detail::vk
