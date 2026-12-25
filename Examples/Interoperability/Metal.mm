#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include <Dune/Window.hpp>

// Window owns the view. This application owns its layer, queue and rendering policy.
int main(int argc, char **argv) try {
  @autoreleasepool {
    dune::Window window{ "Native Metal", 640, 360 };
    auto native = std::get<dune::AppKitHandle>(window.Handle());
    auto view = (__bridge NSView *)native.view;
    auto device = MTLCreateSystemDefaultDevice();
    auto queue = [device newCommandQueue];
    if (!device || !queue) {
      throw std::runtime_error("No Metal command queue");
    }

    auto layer = [CAMetalLayer layer];
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    view.wantsLayer = YES;
    view.layer = layer;

    const bool singleFrame = argc == 2 && std::string_view(argv[1]) == "--once";
    dune::Stopwatch clock;
    bool running = true;
    while (running) {
      @autoreleasepool {
        while (auto event = dune::PollEvent()) {
          if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
            running = false;
            break;
          }
        }
        if (!running) {
          break;
        }
        const auto size = window.FramebufferSize();
        if (!size.x || !size.y) {
          auto event = dune::WaitEvent();
          running =
              event && !event.IsType<dune::EventWindowCloseRequest>() && !event.IsType<dune::EventQuit>();
          continue;
        }
        layer.drawableSize = CGSizeMake(size.x, size.y);
        auto drawable = [layer nextDrawable];
        auto buffer = [queue commandBuffer];
        if (!drawable || !buffer) {
          throw std::runtime_error("Unable to acquire a Metal drawable or command buffer");
        }
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        auto color = pass.colorAttachments[0];
        color.texture = drawable.texture;
        color.loadAction = MTLLoadActionClear;
        color.storeAction = MTLStoreActionStore;
        color.clearColor = MTLClearColorMake(0.06, 0.2 + 0.12 * std::sin(clock.Elapsed().count()), 0.35, 1);
        auto encoder = [buffer renderCommandEncoderWithDescriptor:pass];
        if (!encoder) {
          throw std::runtime_error("Metal render pass creation failed");
        }
        [encoder endEncoding];
        [buffer presentDrawable:drawable];
        [buffer commit];
        if (singleFrame) {
          [buffer waitUntilCompleted];
          if (buffer.status != MTLCommandBufferStatusCompleted) {
            throw std::runtime_error("Metal frame failed");
          }
          break;
        }
      }
    }
    view.layer = nil;
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
