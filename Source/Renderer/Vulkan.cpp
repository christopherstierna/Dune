#include "Compute.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>
#ifdef DUNE_RENDERER_SHADERC
#include <shaderc/shaderc.hpp>
#endif

#include "VulkanSurface.hpp"

namespace dune::detail {
namespace vk {
namespace {
constexpr std::uint32_t rasterCode[] =
#include "RasterSpirv.inc"
    ;
constexpr std::uint32_t presentCode[] =
#include "PresentSpirv.inc"
    ;

static_assert(std::endian::native == std::endian::little);

// Coherent, persistently mapped storage permits subregion updates and exact
// readback without staging or format-dependent image load operations.
struct Buffer {
  std::shared_ptr<Device> device;
  VkBuffer buffer{};
  VkDeviceMemory memory{};
  std::byte *data{};
  std::size_t capacity{};

  Buffer() = default;
  Buffer(const Buffer &) = delete;
  ~Buffer() {
    if (data) {
      vkUnmapMemory(device->handle, memory);
    }
    if (buffer) {
      vkDestroyBuffer(device->handle, buffer, nullptr);
    }
    if (memory) {
      vkFreeMemory(device->handle, memory, nullptr);
    }
  }

  void Allocate(const std::shared_ptr<Device> &driver, std::size_t bytes, bool host = true) {
    device = driver;
    capacity = bytes;
    auto create = Info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    create.size = bytes;
    create.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    device->Check(vkCreateBuffer(device->handle, &create, nullptr, &buffer), "create storage buffer");
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device->handle, buffer, &requirements);
    auto allocation = Info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocation.allocationSize = requirements.size;
    const auto flags = static_cast<VkMemoryPropertyFlags>(
        host ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
             : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    unsigned selected = UINT32_MAX;
    for (unsigned i = 0; i < device->memory.memoryTypeCount; ++i) {
      const auto properties = device->memory.memoryTypes[i].propertyFlags;
      if ((requirements.memoryTypeBits & (1u << i)) && (properties & flags) == flags) {
        selected = i;
        if (!host || (properties & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) {
          break;
        }
      }
    }
    if (selected == UINT32_MAX) {
      throw std::runtime_error("No compatible Vulkan storage memory type");
    }
    allocation.memoryTypeIndex = selected;
    device->Check(vkAllocateMemory(device->handle, &allocation, nullptr, &memory), "allocate buffer memory");
    device->Check(vkBindBufferMemory(device->handle, buffer, memory, 0), "bind buffer memory");
    if (host) {
      void *pointer{};
      device->Check(vkMapMemory(device->handle, memory, 0, bytes, 0, &pointer), "map storage buffer");
      data = static_cast<std::byte *>(pointer);
    }
  }

  VkDescriptorBufferInfo Descriptor() const {
    return { buffer, 0, capacity };
  }
};

struct Texture final : GpuTexture {
  std::shared_ptr<Buffer> pixels = std::make_shared<Buffer>();
  Size2u size{};
};

struct Pipeline final : GpuShader {
  std::shared_ptr<Device> device;
  VkPipeline handle{};

  ~Pipeline() override {
    if (handle) {
      vkDestroyPipeline(device->handle, handle, nullptr);
    }
  }
};

constexpr unsigned bindingsPerSet = 10;
constexpr unsigned dispatchesPerSlot = 512;
constexpr std::size_t arenaSize = 1024 * 1024;
static_assert(RendererCapabilities{}.maxStrokeSegments * 18 * sizeof(Vector2f) + 16384 < arenaSize);

// Two independently fenced slots bound CPU lead, descriptor count and
// temporary geometry. A long frame rolls over on a dispatch boundary.
struct Slot {
  std::shared_ptr<Device> device;
  VkCommandPool pool{};
  VkCommandBuffer commands{};
  VkFence fence{};
  VkSemaphore available{};
  VkDescriptorPool descriptors{};
  std::array<VkDescriptorSet, dispatchesPerSlot> sets{};
  std::vector<std::shared_ptr<GpuTexture>> inputs;
  std::vector<std::shared_ptr<GpuShader>> shaders;
  std::shared_ptr<Buffer> target, converted;
  Buffer arena;
  unsigned count{};
  std::size_t alignment{}, used{};
  bool pending{};

  Slot() = default;
  Slot(const Slot &) = delete;
  ~Slot() {
    if (!device) {
      return;
    }
    if (pool) {
      vkDestroyCommandPool(device->handle, pool, nullptr);
    }
    if (descriptors) {
      vkDestroyDescriptorPool(device->handle, descriptors, nullptr);
    }
    if (fence) {
      vkDestroyFence(device->handle, fence, nullptr);
    }
    if (available) {
      vkDestroySemaphore(device->handle, available, nullptr);
    }
  }

  void Create(const std::shared_ptr<Device> &owner) {
    device = owner;
    alignment = std::max<VkDeviceSize>(16, device->properties.limits.minStorageBufferOffsetAlignment);
    auto create = Info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    create.queueFamilyIndex = device->family;
    create.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    device->Check(vkCreateCommandPool(device->handle, &create, nullptr, &pool), "create command pool");
    auto allocate = Info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    allocate.commandPool = pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    device->Check(vkAllocateCommandBuffers(device->handle, &allocate, &commands), "allocate command buffer");
    const auto sync = Info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    device->Check(vkCreateFence(device->handle, &sync, nullptr, &fence), "create submission fence");
    const auto semaphore = Info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    device->Check(vkCreateSemaphore(device->handle, &semaphore, nullptr, &available),
                  "create acquire semaphore");
    VkDescriptorPoolSize size{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, dispatchesPerSlot * bindingsPerSet };
    auto info = Info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    info.maxSets = dispatchesPerSlot;
    info.poolSizeCount = 1;
    info.pPoolSizes = &size;
    device->Check(vkCreateDescriptorPool(device->handle, &info, nullptr, &descriptors),
                  "create descriptor pool");
    arena.Allocate(device, arenaSize);
    inputs.reserve(dispatchesPerSlot * 6);
    shaders.reserve(dispatchesPerSlot);
  }

  void Wait() {
    if (pending) {
      device->Check(vkWaitForFences(device->handle, 1, &fence, VK_TRUE, UINT64_MAX), "wait for frame");
      pending = false;
    }
    inputs.clear();
    shaders.clear();
    target.reset();
  }

  void Begin(const std::shared_ptr<Buffer> &pixels) {
    Wait();
    target = pixels;
    device->Check(vkResetCommandPool(device->handle, pool, 0), "reset commands");
    auto begin = Info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    device->Check(vkBeginCommandBuffer(commands, &begin), "begin commands");
    count = 0;
    used = 0;
  }

  VkDescriptorBufferInfo Copy(const void *source, std::size_t bytes) {
    used = (used + alignment - 1) & ~(alignment - 1);
    if (used > arenaSize || bytes > arenaSize - used || !bytes) {
      throw std::length_error("Invalid Vulkan geometry size");
    }
    std::memcpy(arena.data + used, source, bytes);
    used += bytes;
    return { arena.buffer, used - bytes, bytes };
  }

  VkDescriptorSet Next(VkDescriptorSetLayout layout) {
    auto &set = sets[count++];
    if (!set) {
      auto allocate = Info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
      allocate.descriptorPool = descriptors;
      allocate.descriptorSetCount = 1;
      allocate.pSetLayouts = &layout;
      device->Check(vkAllocateDescriptorSets(device->handle, &allocate, &set), "allocate descriptors");
    }
    return set;
  }

  void Submit(Surface *window) {
    auto finish = Info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
    finish.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    finish.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                         &finish, 0, nullptr, 0, nullptr);
    device->Check(vkEndCommandBuffer(commands), "finish commands");
    auto submit = Info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (window) {
      submit.waitSemaphoreCount = 1;
      submit.pWaitSemaphores = &available;
      submit.pWaitDstStageMask = &stage;
      submit.signalSemaphoreCount = 1;
      submit.pSignalSemaphores = &window->finished[window->index];
    }
    device->Check(vkResetFences(device->handle, 1, &fence), "reset fence");
    device->Check(vkQueueSubmit(device->queue, 1, &submit, fence), "submit commands");
    pending = true;
  }
};

class Vulkan final : public Gpu {
  Surface window;
  std::shared_ptr<Device> device = window.device;
  VkDescriptorSetLayout descriptors{};
  VkPipelineLayout layout{};
  std::shared_ptr<Pipeline> raster, present;
  std::shared_ptr<GpuTexture> fallback;
  std::shared_ptr<Buffer> target;
  Size2u size{};
  std::array<Slot, 2> slots;
  unsigned index{}, limit{};

public:
  ~Vulkan() override {
    if (device->handle) {
      vkDeviceWaitIdle(device->handle);
      if (layout) {
        vkDestroyPipelineLayout(device->handle, layout, nullptr);
      }
      if (descriptors) {
        vkDestroyDescriptorSetLayout(device->handle, descriptors, nullptr);
      }
    }
  }
  void Open(const std::optional<NativeHandle> &host);
  RendererDeviceInfo DeviceInfo() const override {
    const auto &properties = device->properties;
    RendererDeviceInfo info;
    if (properties.deviceName[0]) {
      info.name = properties.deviceName;
    }
    info.vendor = VendorName(properties.vendorID);
    if (properties.driverVersion) {
      info.driverVersion = std::to_string(properties.driverVersion);
    }
    return info;
  }
  unsigned Limit() const noexcept override {
    return limit;
  }
  bool DeviceLost() const noexcept override {
    return device->lost;
  }
  bool SupportsVsync() const noexcept override {
    return window.fast == VK_PRESENT_MODE_IMMEDIATE_KHR;
  }
  Status SetVsync(bool enabled) override;
#ifdef DUNE_RENDERER_SHADERC
  bool SupportsShaders() const noexcept override {
    return true;
  }
  std::expected<std::shared_ptr<GpuShader>, Error> Compile(std::string_view body) override;
#endif
  std::shared_ptr<GpuTexture> Upload(const Image &image) override;
  Status Update(GpuTexture &texture, const Image &image, Vector2u offset) override;
  std::expected<Image, Error> Read(const GpuTexture &texture) override;
  void Begin(const GpuTexture &texture) override;
  void Abort() noexcept override {
    target.reset();
  }
  Status End(bool display, PixelFormat format) override;

private:
  std::shared_ptr<Pipeline> MakePipeline(std::span<const std::uint32_t> words);
  void Wait();
  void EnsureSpace(std::size_t bytes);
  void Encode(const Batch &batch, std::span<const Vector2f> vertices) override;
  using Resources = std::array<VkDescriptorBufferInfo, bindingsPerSet>;
  void Dispatch(const Resources &resources, const ComputeParameters &parameters, VkPipeline pipeline,
                Size2u grid, unsigned count, unsigned bindings);
  void Convert(PixelFormat format);
};

void Vulkan::Open(const std::optional<NativeHandle> &host) {
  window.Open(host);
  limit = std::min(
      RendererCapabilities{}.maxTextureDimension,
      static_cast<unsigned>(std::sqrt(device->properties.limits.maxStorageBufferRange / sizeof(Color))));
  std::array<VkDescriptorSetLayoutBinding, bindingsPerSet> fields{};
  for (unsigned i = 0; i < fields.size(); ++i) {
    fields[i] = { i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
  }
  auto description =
      Info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
  description.bindingCount = static_cast<unsigned>(fields.size());
  description.pBindings = fields.data();
  device->Check(vkCreateDescriptorSetLayout(device->handle, &description, nullptr, &descriptors),
                "create bindings");
  VkPushConstantRange parameters{ VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(ComputeParameters) };
  auto create = Info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
  create.setLayoutCount = 1;
  create.pSetLayouts = &descriptors;
  create.pushConstantRangeCount = 1;
  create.pPushConstantRanges = &parameters;
  device->Check(vkCreatePipelineLayout(device->handle, &create, nullptr, &layout), "create pipeline layout");
  raster = MakePipeline(rasterCode);
  if (host) {
    present = MakePipeline(presentCode);
  }
  fallback = Upload(Image{ { 1, 1 } });
  for (auto &slot : slots) {
    slot.Create(device);
  }
}

std::shared_ptr<Pipeline> Vulkan::MakePipeline(std::span<const std::uint32_t> words) {
  auto pipeline = std::make_shared<Pipeline>();
  pipeline->device = device;
  auto source = Info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
  source.codeSize = words.size_bytes();
  source.pCode = words.data();
  VkShaderModule module{};
  device->Check(vkCreateShaderModule(device->handle, &source, nullptr, &module), "load compute shader");
  auto create = Info<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
  create.layout = layout;
  create.stage = Info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
  create.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  create.stage.module = module;
  create.stage.pName = "main";
  const auto status =
      vkCreateComputePipelines(device->handle, VK_NULL_HANDLE, 1, &create, nullptr, &pipeline->handle);
  vkDestroyShaderModule(device->handle, module, nullptr);
  device->Check(status, "create compute pipeline");
  return pipeline;
}

#ifdef DUNE_RENDERER_SHADERC
std::expected<std::shared_ptr<GpuShader>, Error> Vulkan::Compile(std::string_view body) {
  try {
    shaderc::Compiler compiler;
    shaderc::CompileOptions options;
    options.AddMacroDefinition("DUNE_SPIRV", "1");
    options.SetSourceLanguage(shaderc_source_language_hlsl);
    options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_1);
    options.SetOptimizationLevel(shaderc_optimization_level_performance);
    const auto result =
        compiler.CompileGlslToSpv(CustomHlsl(body), shaderc_compute_shader, "Dune.hlsl", options);
    if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, result.GetErrorMessage() });
    }
    return MakePipeline(std::span{ result.cbegin(), result.cend() });
  } catch (const std::exception &error) {
    return std::unexpected(Error{ DeviceLost() ? ErrorCode::DeviceLost : ErrorCode::Platform, error.what() });
  }
}
#endif

Gpu::Status Vulkan::SetVsync(bool enabled) {
  if (!window.surface || (!enabled && !SupportsVsync())) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No matching Vulkan presentation mode" });
  }
  window.dirty |= window.vsync != enabled;
  window.vsync = enabled;
  return {};
}

void Vulkan::Wait() {
  for (auto &slot : slots) {
    slot.Wait();
  }
}

std::shared_ptr<GpuTexture> Vulkan::Upload(const Image &image) {
  auto result = std::make_shared<Texture>();
  result->size = image.Size();
  result->pixels->Allocate(device, image.Pixels().size_bytes());
  std::memcpy(result->pixels->data, image.Pixels().data(), image.Pixels().size_bytes());
  return result;
}

Gpu::Status Vulkan::Update(GpuTexture &texture, const Image &image, Vector2u offset) {
  try {
    Wait();
    auto &resource = static_cast<Texture &>(texture);
    for (unsigned row = 0; row < image.Size().y; ++row) {
      const auto index = (row + offset.y) * resource.size.x + offset.x;
      std::memcpy(resource.pixels->data + index * sizeof(Color), image.Pixels().data() + row * image.Size().x,
                  image.Size().x * sizeof(Color));
    }
    return {};
  } catch (const std::exception &error) {
    return std::unexpected(Error{ DeviceLost() ? ErrorCode::DeviceLost : ErrorCode::Platform, error.what() });
  }
}

std::expected<Image, Error> Vulkan::Read(const GpuTexture &texture) {
  try {
    Wait();
    const auto &resource = static_cast<const Texture &>(texture);
    Image result{ resource.size };
    std::memcpy(result.Pixels().data(), resource.pixels->data, result.Pixels().size_bytes());
    return result;
  } catch (const std::exception &error) {
    return std::unexpected(Error{ DeviceLost() ? ErrorCode::DeviceLost : ErrorCode::Platform, error.what() });
  }
}

void Vulkan::Begin(const GpuTexture &texture) {
  if (DeviceLost()) {
    throw std::runtime_error("Vulkan device lost, recreate renderer");
  }
  const auto &resource = static_cast<const Texture &>(texture);
  target = resource.pixels;
  size = resource.size;
  slots[index].Begin(target);
}

void Vulkan::EnsureSpace(std::size_t bytes) {
  auto &slot = slots[index];
  if (slot.count == dispatchesPerSlot || slot.used + bytes + slot.alignment * 3 > arenaSize) {
    slot.Submit(nullptr);
    index = 1 - index;
    slots[index].Begin(target);
  }
}

void Vulkan::Dispatch(const Resources &resources, const ComputeParameters &parameters, VkPipeline pipeline,
                      Size2u grid, unsigned count, unsigned bindings) {
  auto &slot = slots[index];
  const auto set = slot.Next(descriptors);
  // All consecutive bindings have the same descriptor type and stage flags.
  auto update = Info<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
  update.dstSet = set;
  update.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  update.descriptorCount = bindings;
  update.pBufferInfo = resources.data();
  vkUpdateDescriptorSets(device->handle, 1, &update, 0, nullptr);
  // Also orders previous submissions on this queue. A render target can
  // immediately become an input of the next frame, without a CPU readback.
  auto barrier = Info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
  barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
  vkCmdPipelineBarrier(slot.commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
  vkCmdBindPipeline(slot.commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
  vkCmdBindDescriptorSets(slot.commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
  vkCmdPushConstants(slot.commands, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(parameters), &parameters);
  vkCmdDispatch(slot.commands, (grid.x + 7) / 8, (grid.y + 7) / 8, count);
}

void Vulkan::Encode(const Batch &batch, std::span<const Vector2f> vertices) {
  const auto commandBytes = batch.count * sizeof(DrawCommand);
  const auto clipBytes = std::max(1u, batch.clipCount) * sizeof(Vector2f);
  const Vector2f dummy{};
  if (vertices.empty()) {
    vertices = { &dummy, 1 };
  }
  EnsureSpace(commandBytes + vertices.size_bytes() + clipBytes);
  auto &slot = slots[index];
  Resources resources{};
  resources[0] = target->Descriptor();
  const auto bind = [&](unsigned binding, const std::shared_ptr<GpuTexture> &input) {
    if (input) {
      slot.inputs.push_back(input);
    }
    const auto &texture = static_cast<const Texture &>(*(input ? input : fallback));
    resources[binding] = texture.pixels->Descriptor();
    return texture.size;
  };
  ComputeParameters parameters{ size, bind(1, batch.source), bind(2, batch.next) };
  parameters.uniforms = bindings.parameters;
  for (unsigned i = 0; i < bindings.masks.size(); ++i) {
    bind(3 + i, bindings.masks[i]);
  }
  resources[7] = slot.Copy(batch.commands.data(), commandBytes);
  resources[8] = slot.Copy(vertices.data(), vertices.size_bytes());
  resources[9] = slot.Copy(batch.clips.data(), clipBytes);
  auto pipeline = raster->handle;
  if (bindings.shader) {
    slot.shaders.push_back(bindings.shader);
    pipeline = static_cast<const Pipeline &>(*bindings.shader).handle;
  }
  Dispatch(resources, parameters, pipeline, batch.grid, batch.count, bindingsPerSet);
}

void Vulkan::Convert(PixelFormat format) {
  window.Resize(size);
  EnsureSpace(0);
  auto &slot = slots[index];
  if (!slot.converted || slot.converted->capacity != target->capacity) {
    auto buffer = std::make_shared<Buffer>();
    buffer->Allocate(device, target->capacity, false);
    slot.converted = std::move(buffer);
  }
  Resources resources{};
  resources[0] = slot.converted->Descriptor();
  resources[1] = target->Descriptor();
  ComputeParameters parameters{ size, size };
  parameters.format = static_cast<unsigned>(format);
  parameters.blueFirst =
      window.format == VK_FORMAT_B8G8R8A8_UNORM || window.format == VK_FORMAT_B8G8R8A8_SRGB;
  Dispatch(resources, parameters, present->handle, size, 1, 2);
  auto barrier = Info<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
  barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  vkCmdPipelineBarrier(slot.commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                       1, &barrier, 0, nullptr, 0, nullptr);
  window.Acquire(slot.available);
  window.Copy(slot.commands, slot.converted->buffer);
}

Gpu::Status Vulkan::End(bool display, PixelFormat format) {
  if (display) {
    Convert(format);
  }
  slots[index].Submit(display ? &window : nullptr);
  index = 1 - index;
  target.reset();
  if (display) {
    window.Present();
  }
  return {};
}
} // namespace
} // namespace vk

std::unique_ptr<Gpu> CreateVulkan(std::optional<NativeHandle> host) {
  auto result = std::make_unique<vk::Vulkan>();
  result->Open(host);
  return result;
}
} // namespace dune::detail
