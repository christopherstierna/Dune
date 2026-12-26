#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>
#include <memory>

#include <Dune/Window.hpp>

// Keep Objective-C ownership separate from Vulkan-Hpp's plain C++ types.
namespace examples {
std::shared_ptr<void> AttachLayer(dune::AppKitHandle native) {
  @autoreleasepool {
    auto view = (__bridge NSView *)native.view;
    auto layer = [CAMetalLayer layer];
    layer.frame = view.bounds;
    layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
    layer.contentsScale = view.window.backingScaleFactor;
    view.wantsLayer = YES;
    [view.layer addSublayer:layer];
    return { (__bridge_retained void *)layer, [](void *pointer) {
              auto owned = (__bridge_transfer CAMetalLayer *)pointer;
              [owned removeFromSuperlayer];
            } };
  }
}

void ResizeLayer(void *pointer, dune::Size2u size) {
  auto layer = (__bridge CAMetalLayer *)pointer;
  layer.drawableSize = CGSizeMake(size.x, size.y);
}
} // namespace examples
