#include "CameraCapture.hpp"

#import <AVFoundation/AVFoundation.h>
#include <future>
#include <type_traits>

// Retain at most one native buffer. Never convert on the capture queue and
// never let a queued callback refer to the public Camera object.
@interface DuneCameraReceiver : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate> {
  CVPixelBufferRef latest;
}
- (CVPixelBufferRef)takeFrame CF_RETURNS_RETAINED;
@end

@implementation DuneCameraReceiver
- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)sample
           fromConnection:(AVCaptureConnection *)connection {
  CVPixelBufferRef pixels = CMSampleBufferGetImageBuffer(sample);
  if (pixels) {
    @synchronized(self) {
      CVPixelBufferRelease(latest);
      latest = CVPixelBufferRetain(pixels);
    }
  }
}

- (CVPixelBufferRef)takeFrame {
  @synchronized(self) {
    return std::exchange(latest, nullptr);
  }
}

- (void)dealloc {
  CVPixelBufferRelease(latest);
}
@end

namespace dune {
namespace {
NSArray<AVCaptureDevice *> *VideoInputs() {
  NSArray<AVCaptureDeviceType> *types;
  if (@available(macOS 14.0, *)) {
    types = @[
      AVCaptureDeviceTypeBuiltInWideAngleCamera, AVCaptureDeviceTypeExternal,
      AVCaptureDeviceTypeContinuityCamera
    ];
  } else {
    // The replacement constant is unavailable before macOS 14.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    types = @[ AVCaptureDeviceTypeBuiltInWideAngleCamera, AVCaptureDeviceTypeExternalUnknown ];
#pragma clang diagnostic pop
  }

  return [AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types
                                                                mediaType:AVMediaTypeVideo
                                                                 position:AVCaptureDevicePositionUnspecified]
      .devices;
}

std::string Text(NSString *value) {
  const char *text = value.UTF8String;
  return text ? text : "";
}

CameraDeviceInfo Describe(AVCaptureDevice *device) {
  return { Text(device.uniqueID), Text(device.localizedName) };
}

std::expected<void, Error> Authorize() {
  // Requesting access without a purpose string can terminate the host process.
  NSString *reason = [NSBundle.mainBundle objectForInfoDictionaryKey:@"NSCameraUsageDescription"];
  if (![reason isKindOfClass:NSString.class] || !reason.length) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Add NSCameraUsageDescription to Info.plist" });
  }
  auto status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
  if (status == AVAuthorizationStatusNotDetermined) {
    // Open is synchronous, but the system may deliver a response after the
    // timeout. Only the promise survives the call, never a camera or UI owner.
    auto response = std::make_shared<std::promise<bool>>();
    auto answer = response->get_future();
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                             completionHandler:^(BOOL granted) {
                               response->set_value(granted);
                             }];
    if (answer.wait_for(std::chrono::seconds{ 60 }) != std::future_status::ready) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Timed out waiting for camera permission" });
    }
    status = answer.get() ? AVAuthorizationStatusAuthorized : AVAuthorizationStatusDenied;
  }
  if (status != AVAuthorizationStatusAuthorized) {
    return std::unexpected(
        Error{ ErrorCode::Platform, "Camera access denied. Check macOS privacy settings" });
  }
  return {};
}

struct LockedFrame {
  CVPixelBufferRef pixels;

  ~LockedFrame() {
    CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
  }
};

detail::CameraResult Convert(CVPixelBufferRef pixels) {
  if (CVPixelBufferGetPixelFormatType(pixels) != kCVPixelFormatType_32BGRA) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Expected a BGRA camera frame" });
  }
  const auto width = CVPixelBufferGetWidth(pixels);
  const auto height = CVPixelBufferGetHeight(pixels);
  if (!detail::CameraSizeFits(width, height)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Camera frame exceeds image dimensions" });
  }

  if (CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
    return std::unexpected(Error{ ErrorCode::Platform, "Could not lock the camera frame" });
  }
  const LockedFrame lock{ pixels };
  auto *data = static_cast<const std::uint8_t *>(CVPixelBufferGetBaseAddress(pixels));
  if (!data) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Empty camera frame" });
  }
  return detail::CameraPixels({ static_cast<unsigned>(width), static_cast<unsigned>(height) },
                              { data, CVPixelBufferGetDataSize(pixels) },
                              CVPixelBufferGetBytesPerRow(pixels));
}

struct AppleCamera final : detail::CameraStream {
  AVCaptureDevice *device = nil;
  AVCaptureSession *session = [AVCaptureSession new];
  AVCaptureVideoDataOutput *output = [AVCaptureVideoDataOutput new];
  DuneCameraReceiver *receiver = [DuneCameraReceiver new];
  dispatch_queue_t queue = dispatch_queue_create("dune.camera", DISPATCH_QUEUE_SERIAL);

  ~AppleCamera() override {
    @autoreleasepool {
      [session stopRunning];
      [output setSampleBufferDelegate:nil queue:nullptr];
      dispatch_sync(queue, ^{
                        // Drain deliveries while the receiver still exists.
                    });
    }
  }

  detail::CameraResult Poll() override {
    @autoreleasepool {
      if (!session.running || !device.connected) {
        return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera disconnected or stopped" });
      }

      std::unique_ptr<std::remove_pointer_t<CVPixelBufferRef>, decltype(&CVPixelBufferRelease)> pixels{
        [receiver takeFrame], CVPixelBufferRelease
      };
      if (!pixels) {
        return std::nullopt;
      }
      return Convert(pixels.get());
    }
  }
};
} // namespace

std::expected<std::vector<CameraDeviceInfo>, Error> CameraDevices() {
  @autoreleasepool {
    std::vector<CameraDeviceInfo> result;
    for (AVCaptureDevice *device in VideoInputs()) {
      auto info = Describe(device);
      if (!info.id.empty() && info.id.size() <= 4096) {
        result.push_back(std::move(info));
      }
    }
    return result;
  }
}

std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view id) {
  @autoreleasepool {
    AVCaptureDevice *device = nil;
    if (id.empty()) {
      device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    } else {
      for (AVCaptureDevice *candidate in VideoInputs()) {
        if (id == Text(candidate.uniqueID)) {
          device = candidate;
          break;
        }
      }
    }
    if (!device) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Requested camera was not found" });
    }
    if (auto permission = Authorize(); !permission) {
      return std::unexpected(std::move(permission.error()));
    }

    auto camera = std::make_unique<AppleCamera>();
    camera->device = device;
    camera->info = Describe(device);
    NSError *error = nil;
    AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
    if (!input || ![camera->session canAddInput:input]) {
      return std::unexpected(Error{ ErrorCode::Platform,
                                    error ? Text(error.localizedDescription) : "Camera input unavailable" });
    }
    [camera->session addInput:input];
    if (![camera->session canAddOutput:camera->output]) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Camera output unavailable" });
    }
    [camera->session addOutput:camera->output];
    if (![camera->output.availableVideoCVPixelFormatTypes containsObject:@(kCVPixelFormatType_32BGRA)]) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Camera does not offer BGRA frames" });
    }

    camera->output.videoSettings =
        @{(NSString *)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
    camera->output.alwaysDiscardsLateVideoFrames = YES;
    [camera->output setSampleBufferDelegate:camera->receiver queue:camera->queue];
    [camera->session startRunning];
    if (!camera->session.running) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not start camera capture" });
    }
    return camera;
  }
}
} // namespace dune
