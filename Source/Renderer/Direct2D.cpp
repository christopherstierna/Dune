#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "Compute.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

// clang-format off
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
// clang-format on

namespace dune::detail {
namespace {
using Microsoft::WRL::ComPtr;

void Check(HRESULT result, const char *operation) {
  if (FAILED(result)) {
    throw std::runtime_error(std::string(operation) + " failed, HRESULT " + std::to_string(result));
  }
}

struct Storage {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> input;
  ComPtr<ID3D11UnorderedAccessView> output;
  unsigned capacity{};
};

struct DirectTexture final : GpuTexture {
  Storage pixels;
  Size2u size{};
};

struct DirectShader final : GpuShader {
  ComPtr<ID3D11ComputeShader> pipeline;
};

// The compute pass writes a normal RGBA8 DXGI texture. Direct2D consumes
// that surface on the same D3D device, without a GPU-to-CPU round trip.
struct Presentation {
  ComPtr<ID2D1DeviceContext> canvas;
  ComPtr<IDXGISwapChain1> swapchain;
  ComPtr<ID2D1Bitmap1> input, back;
  ComPtr<ID3D11UnorderedAccessView> output;
  Size2u size{};
  bool vsync = true;

  void Open(ID3D11Device *device, HWND window) {
    ComPtr<IDXGIDevice> dxgi;
    Check(device->QueryInterface(IID_PPV_ARGS(dxgi.GetAddressOf())), "Query DXGI device");
    ComPtr<ID2D1Device> drawing;
    Check(D2D1CreateDevice(dxgi.Get(), nullptr, drawing.GetAddressOf()), "Create Direct2D device");
    Check(drawing->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, canvas.GetAddressOf()),
          "Create Direct2D context");
    if (!canvas->IsDxgiFormatSupported(DXGI_FORMAT_R8G8B8A8_UNORM)) {
      throw std::runtime_error("Direct2D cannot draw RGBA8 on this device");
    }
    canvas->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    canvas->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);

    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    Check(dxgi->GetAdapter(adapter.GetAddressOf()), "Get graphics adapter");
    Check(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())), "Get DXGI factory");
    DXGI_SWAP_CHAIN_DESC1 descriptor{};
    descriptor.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    descriptor.SampleDesc.Count = 1;
    descriptor.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    descriptor.BufferCount = 2;
    descriptor.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    descriptor.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    descriptor.Scaling = DXGI_SCALING_STRETCH;
    Check(factory->CreateSwapChainForHwnd(device, window, &descriptor, nullptr, nullptr,
                                          swapchain.GetAddressOf()),
          "Create HWND swapchain");
    // Window owns fullscreen state, keyboard handling and display changes.
    Check(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER),
          "Preserve Dune fullscreen ownership");
  }

  void Resize(ID3D11Device *device, Size2u requested) {
    if (requested == size) {
      return;
    }
    canvas->SetTarget(nullptr);
    back.Reset();
    input.Reset();
    output.Reset();
    size = {};
    Check(swapchain->ResizeBuffers(0, requested.x, requested.y, DXGI_FORMAT_UNKNOWN, 0),
          "Resize DXGI swapchain");
    ComPtr<IDXGISurface> drawable;
    Check(swapchain->GetBuffer(0, IID_PPV_ARGS(drawable.GetAddressOf())), "Get swapchain image");
    D2D1_BITMAP_PROPERTIES1 properties{};
    properties.dpiX = properties.dpiY = 96;
    properties.pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE };
    properties.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    Check(canvas->CreateBitmapFromDxgiSurface(drawable.Get(), &properties, back.GetAddressOf()),
          "Attach Direct2D target");

    D3D11_TEXTURE2D_DESC descriptor{};
    descriptor.Width = requested.x;
    descriptor.Height = requested.y;
    descriptor.MipLevels = descriptor.ArraySize = descriptor.SampleDesc.Count = 1;
    descriptor.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    descriptor.Usage = D3D11_USAGE_DEFAULT;
    descriptor.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> converted;
    Check(device->CreateTexture2D(&descriptor, nullptr, converted.GetAddressOf()), "Create display texture");
    Check(device->CreateUnorderedAccessView(converted.Get(), nullptr, output.GetAddressOf()),
          "Bind display texture");
    ComPtr<IDXGISurface> source;
    Check(converted.As(&source), "Query display surface");
    properties.pixelFormat = { descriptor.Format, D2D1_ALPHA_MODE_PREMULTIPLIED };
    properties.bitmapOptions = D2D1_BITMAP_OPTIONS_NONE;
    Check(canvas->CreateBitmapFromDxgiSurface(source.Get(), &properties, input.GetAddressOf()),
          "Attach Direct2D source");
    size = requested;
  }

  HRESULT Present() {
    canvas->SetTarget(back.Get());
    canvas->BeginDraw();
    canvas->DrawBitmap(input.Get(), nullptr, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, nullptr,
                       nullptr);
    const auto result = canvas->EndDraw();
    canvas->SetTarget(nullptr);
    return FAILED(result) ? result : swapchain->Present(vsync ? 1 : 0, 0);
  }
};

class Direct2D final : public Gpu {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11Buffer> parameters;
  Storage commands, points, clips;
  std::shared_ptr<DirectShader> raster, convert;
  std::shared_ptr<GpuTexture> fallback;
  const DirectTexture *target{};
  Presentation window;
  bool lost{};

public:
  explicit Direct2D(HWND host);
  RendererDeviceInfo DeviceInfo() const override;
  ~Direct2D() override {
    // Flip-model swapchains are unique per HWND. Drop the Direct2D views
    // and swapchain before flushing D3D11's deferred destruction queue so
    // another renderer can immediately reuse the same window.
    context->ClearState();
    window = {};
    context->Flush();
  }
  bool SupportsShaders() const noexcept override {
    return true;
  }
  bool SupportsVsync() const noexcept override {
    return window.swapchain.Get() != nullptr;
  }
  // Conservatively cap packed structured buffers below the D3D11 element limit.
  unsigned Limit() const noexcept override {
    return 8192;
  }
  bool DeviceLost() const noexcept override {
    return lost || FAILED(device->GetDeviceRemovedReason());
  }
  Status SetVsync(bool enabled) override;
  std::expected<std::shared_ptr<GpuShader>, Error> Compile(std::string_view body) override;
  std::shared_ptr<GpuTexture> Upload(const Image &image) override;
  Status Update(GpuTexture &texture, const Image &image, Vector2u offset) override;
  std::expected<Image, Error> Read(const GpuTexture &texture) override;
  void Begin(const GpuTexture &handle) override;
  void Abort() noexcept override {
    target = nullptr;
    context->ClearState();
  }
  Status End(bool present, PixelFormat format) override;

private:
  Direct2D();
  std::shared_ptr<DirectShader> MakePipeline(std::string_view source, bool presentation = false);
  Storage Allocate(std::size_t bytes, unsigned stride, const void *initial = nullptr);
  void Write(Storage &storage, const void *source, std::size_t bytes, unsigned stride);
  void Encode(const Batch &batch, std::span<const Vector2f> vertices) override;
  void Dispatch(ID3D11ComputeShader *shader, ID3D11UnorderedAccessView *output,
                std::array<ID3D11ShaderResourceView *, 9> inputs, const ComputeParameters &values,
                Size2u grid, unsigned count);
  Error Failure(const std::exception &error) const {
    return Error{ DeviceLost() ? ErrorCode::DeviceLost : ErrorCode::Platform, error.what() };
  }
};

RendererDeviceInfo Direct2D::DeviceInfo() const {
  RendererDeviceInfo info;
  ComPtr<IDXGIDevice> dxgi;
  ComPtr<IDXGIAdapter> adapter;
  if (FAILED(device.As(&dxgi)) || FAILED(dxgi->GetAdapter(adapter.GetAddressOf()))) {
    return info;
  }
  DXGI_ADAPTER_DESC description{};
  if (SUCCEEDED(adapter->GetDesc(&description))) {
    info.vendor = VendorName(description.VendorId);
    char text[512]{};
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, description.Description, -1, text,
                            static_cast<int>(sizeof(text)), nullptr, nullptr) > 1) {
      info.name = text;
    }
  }
  LARGE_INTEGER version{};
  if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version)) && version.QuadPart) {
    info.driverVersion =
        std::to_string(HIWORD(version.HighPart)) + "." + std::to_string(LOWORD(version.HighPart)) + "." +
        std::to_string(HIWORD(version.LowPart)) + "." + std::to_string(LOWORD(version.LowPart));
  }
  return info;
}

// Complete device construction first so even a failed window attachment runs
// the destructor and flushes deferred swapchain destruction before a retry.
Direct2D::Direct2D(HWND host) : Direct2D() {
  if (host) {
    convert = MakePipeline(RasterSource, true);
    window.Open(device.Get(), host);
  }
}

Direct2D::Direct2D() {
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                          &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                          context.GetAddressOf()),
        "Create hardware D3D11 device");
  raster = MakePipeline(RasterSource);
  D3D11_BUFFER_DESC descriptor{};
  descriptor.ByteWidth = sizeof(ComputeParameters);
  descriptor.Usage = D3D11_USAGE_DEFAULT;
  descriptor.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  Check(device->CreateBuffer(&descriptor, nullptr, parameters.GetAddressOf()), "Create compute parameters");
  fallback = Upload(Image{ { 1, 1 } });
}

std::shared_ptr<DirectShader> Direct2D::MakePipeline(std::string_view source, bool presentation) {
  const D3D_SHADER_MACRO flags[] = { { "DUNE_PRESENT", "1" }, { nullptr, nullptr } };
  ComPtr<ID3DBlob> code, diagnostic;
  const auto status =
      D3DCompile(source.data(), source.size(), "Dune.hlsl", presentation ? flags : nullptr, nullptr, "main",
                 "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                 code.GetAddressOf(), diagnostic.GetAddressOf());
  if (FAILED(status) && diagnostic) {
    throw std::invalid_argument(
        std::string(static_cast<const char *>(diagnostic->GetBufferPointer()), diagnostic->GetBufferSize()));
  }
  Check(status, "Compile D3D11 shader");
  auto shader = std::make_shared<DirectShader>();
  Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                    shader->pipeline.GetAddressOf()),
        "Create D3D11 compute pipeline");
  return shader;
}

std::expected<std::shared_ptr<GpuShader>, Error> Direct2D::Compile(std::string_view body) {
  try {
    return MakePipeline(CustomHlsl(body));
  } catch (const std::invalid_argument &error) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, error.what() });
  } catch (const std::exception &error) {
    return std::unexpected(Failure(error));
  }
}

Gpu::Status Direct2D::SetVsync(bool enabled) {
  if (!SupportsVsync()) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No HWND swapchain" });
  }
  window.vsync = enabled;
  return {};
}

Storage Direct2D::Allocate(std::size_t bytes, unsigned stride, const void *initial) {
  Storage resource;
  resource.capacity = static_cast<unsigned>(bytes);
  D3D11_BUFFER_DESC descriptor{};
  descriptor.ByteWidth = resource.capacity;
  descriptor.StructureByteStride = stride;
  descriptor.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
  descriptor.Usage = D3D11_USAGE_DEFAULT;
  descriptor.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  if (initial) {
    descriptor.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
  }
  D3D11_SUBRESOURCE_DATA data{ initial, 0, 0 };
  Check(device->CreateBuffer(&descriptor, initial ? &data : nullptr, resource.buffer.GetAddressOf()),
        "Allocate D3D11 storage");
  D3D11_SHADER_RESOURCE_VIEW_DESC view{};
  view.Format = DXGI_FORMAT_UNKNOWN;
  view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
  view.Buffer.NumElements = resource.capacity / stride;
  Check(device->CreateShaderResourceView(resource.buffer.Get(), &view, resource.input.GetAddressOf()),
        "Create buffer view");
  if (initial) {
    D3D11_UNORDERED_ACCESS_VIEW_DESC output{};
    output.Format = DXGI_FORMAT_UNKNOWN;
    output.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    output.Buffer.NumElements = view.Buffer.NumElements;
    Check(device->CreateUnorderedAccessView(resource.buffer.Get(), &output, resource.output.GetAddressOf()),
          "Create destination view");
  }
  return resource;
}

std::shared_ptr<GpuTexture> Direct2D::Upload(const Image &image) {
  auto texture = std::make_shared<DirectTexture>();
  texture->size = image.Size();
  texture->pixels = Allocate(image.Pixels().size_bytes(), sizeof(Color), image.Pixels().data());
  return texture;
}

Gpu::Status Direct2D::Update(GpuTexture &texture, const Image &image, Vector2u offset) {
  auto &resource = static_cast<DirectTexture &>(texture);
  const auto size = image.Size();
  if (size == resource.size) {
    context->UpdateSubresource(resource.pixels.buffer.Get(), 0, nullptr, image.Pixels().data(), 0, 0);
  } else {
    for (unsigned row = 0; row < size.y; ++row) {
      // A buffer box uses byte offsets, including for structured resources.
      const unsigned start = ((offset.y + row) * resource.size.x + offset.x) * sizeof(Color);
      const D3D11_BOX range{ start, 0, 0, start + size.x * 4u, 1, 1 };
      context->UpdateSubresource(resource.pixels.buffer.Get(), 0, &range,
                                 image.Pixels().data() + row * size.x, 0, 0);
    }
  }
  if (DeviceLost()) {
    return std::unexpected(Error{ ErrorCode::DeviceLost, "D3D11 device removed during update" });
  }
  return {};
}

std::expected<Image, Error> Direct2D::Read(const GpuTexture &texture) {
  try {
    const auto &resource = static_cast<const DirectTexture &>(texture);
    Image result{ resource.size };
    D3D11_BUFFER_DESC descriptor{};
    descriptor.ByteWidth = resource.pixels.capacity;
    descriptor.Usage = D3D11_USAGE_STAGING;
    descriptor.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    Check(device->CreateBuffer(&descriptor, nullptr, staging.GetAddressOf()), "Create D3D11 readback");
    context->CopyResource(staging.Get(), resource.pixels.buffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read D3D11 buffer");
    std::memcpy(result.Pixels().data(), mapped.pData, result.Pixels().size_bytes());
    context->Unmap(staging.Get(), 0);
    return result;
  } catch (const std::exception &error) {
    return std::unexpected(Failure(error));
  }
}

void Direct2D::Begin(const GpuTexture &handle) {
  if (DeviceLost()) {
    throw std::runtime_error("D3D11 device lost, recreate renderer");
  }
  target = &static_cast<const DirectTexture &>(handle);
}

void Direct2D::Write(Storage &storage, const void *source, std::size_t bytes, unsigned stride) {
  if (storage.capacity < bytes) {
    storage = Allocate(std::max(bytes, std::size_t{ 4096 } / stride * stride), stride);
  }
  const D3D11_BOX range{ 0, 0, 0, static_cast<unsigned>(bytes), 1, 1 };
  context->UpdateSubresource(storage.buffer.Get(), 0, &range, source, 0, 0);
}

void Direct2D::Dispatch(ID3D11ComputeShader *shader, ID3D11UnorderedAccessView *output,
                        std::array<ID3D11ShaderResourceView *, 9> inputs, const ComputeParameters &values,
                        Size2u grid, unsigned count) {
  context->UpdateSubresource(parameters.Get(), 0, nullptr, &values, 0, 0);
  context->CSSetConstantBuffers(10, 1, parameters.GetAddressOf());
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(1, static_cast<unsigned>(inputs.size()), inputs.data());
  context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
  context->Dispatch((grid.x + 7) / 8, (grid.y + 7) / 8, count);
  // Release all aliases before updating a geometry range or switching a
  // completed target to an SRV. D3D11 orders dependent immediate commands.
  inputs.fill(nullptr);
  output = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
  context->CSSetShaderResources(1, static_cast<unsigned>(inputs.size()), inputs.data());
  context->CSSetShader(nullptr, nullptr, 0);
}

void Direct2D::Encode(const Batch &batch, std::span<const Vector2f> vertices) {
  const Vector2f unused{};
  if (vertices.empty()) {
    vertices = { &unused, 1 };
  }
  Write(commands, batch.commands.data(), batch.count * sizeof(DrawCommand), sizeof(DrawCommand));
  Write(points, vertices.data(), vertices.size_bytes(), sizeof(Vector2f));
  Write(clips, batch.clips.data(), std::max(1u, batch.clipCount) * sizeof(Vector2f), sizeof(Vector2f));
  std::array<ID3D11ShaderResourceView *, 9> inputs{};
  const auto bind = [&](unsigned index, const std::shared_ptr<GpuTexture> &input) {
    const auto &texture = static_cast<const DirectTexture &>(*(input ? input : fallback));
    inputs[index] = texture.pixels.input.Get();
    return texture.size;
  };
  ComputeParameters values{ target->size, bind(0, batch.source), bind(1, batch.next) };
  values.uniforms = bindings.parameters;
  for (unsigned i = 0; i < bindings.masks.size(); ++i) {
    bind(2 + i, bindings.masks[i]);
  }
  inputs[6] = commands.input.Get();
  inputs[7] = points.input.Get();
  inputs[8] = clips.input.Get();
  auto *pipeline = bindings.shader ? static_cast<const DirectShader &>(*bindings.shader).pipeline.Get()
                                   : raster->pipeline.Get();
  Dispatch(pipeline, target->pixels.output.Get(), inputs, values, batch.grid, batch.count);
}

Gpu::Status Direct2D::End(bool present, PixelFormat format) {
  const auto *frame = std::exchange(target, nullptr);
  if (present) {
    window.Resize(device.Get(), frame->size);
    ComputeParameters values{ frame->size, frame->size };
    values.format = static_cast<unsigned>(format);
    Dispatch(convert->pipeline.Get(), window.output.Get(), { frame->pixels.input.Get() }, values, frame->size,
             1);
    auto result = window.Present();
    lost |= result == D2DERR_RECREATE_TARGET || result == DXGI_ERROR_DEVICE_REMOVED ||
            result == DXGI_ERROR_DEVICE_RESET;
    Check(result, "Present Direct2D frame");
  }
  if (DeviceLost()) {
    return std::unexpected(Error{ ErrorCode::DeviceLost, "D3D11 device removed, recreate renderer" });
  }
  return {};
}
} // namespace

std::unique_ptr<Gpu> CreateDirect2D(HWND__ *host) {
  return std::make_unique<Direct2D>(host);
}
} // namespace dune::detail
