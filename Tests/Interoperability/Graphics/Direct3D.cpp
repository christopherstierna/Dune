#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "Loop.hpp"

// clang-format off
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
// clang-format on

namespace {
void Check(HRESULT result) {
  if (FAILED(result)) {
    throw std::runtime_error("D3D11 error " + std::to_string(result));
  }
}
} // namespace

int main(int argc, char **argv) try {
  using Microsoft::WRL::ComPtr;
  dune::Window window{ "Native Direct3D 11", 640, 360 };
  const auto hwnd = std::get<dune::Win32Handle>(window.Handle()).window;
  DXGI_SWAP_CHAIN_DESC descriptor{};
  descriptor.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  descriptor.SampleDesc.Count = 1;
  descriptor.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  descriptor.BufferCount = 2;
  descriptor.OutputWindow = hwnd;
  descriptor.Windowed = TRUE;
  descriptor.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGISwapChain> swapchain;
  Check(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                      D3D11_SDK_VERSION, &descriptor, swapchain.GetAddressOf(),
                                      device.GetAddressOf(), nullptr, context.GetAddressOf()));
  ComPtr<IDXGIFactory> factory;
  Check(swapchain->GetParent(IID_PPV_ARGS(factory.GetAddressOf())));
  Check(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER));

  ComPtr<ID3D11RenderTargetView> target;
  dune::Size2u previous{};
  examples::Run(window, argc, argv, [&](dune::Size2u size, const auto &color) {
    if (size != previous) {
      target.Reset();
      Check(swapchain->ResizeBuffers(0, size.x, size.y, DXGI_FORMAT_UNKNOWN, 0));
      ComPtr<ID3D11Texture2D> back;
      Check(swapchain->GetBuffer(0, IID_PPV_ARGS(back.GetAddressOf())));
      Check(device->CreateRenderTargetView(back.Get(), nullptr, target.GetAddressOf()));
      previous = size;
    }
    context->ClearRenderTargetView(target.Get(), color.data());
    Check(swapchain->Present(1, 0));
  });
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
