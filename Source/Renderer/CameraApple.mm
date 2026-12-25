#include "CameraCapture.hpp"

#import <AVFoundation/AVFoundation.h>
#include <future>
#include <type_traits>

namespace {
struct ReleasePixelBuffer {
  void operator()(CVPixelBufferRef pixels) const noexcept {
    CVPixelBufferRelease(pixels);
  }
};

struct AppleFrame {
  std::unique_ptr<std::remove_pointer_t<CVPixelBufferRef>, ReleasePixelBuffer> pixels;
  CMTime timestamp;
};
} // namespace

// Keep native buffers in a bounded queue. Never convert on the capture queue
// and never let a queued callback refer to the public Camera object.
@interface DuneCameraReceiver : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate> {
@public
  dune::detail::CameraQueue<AppleFrame> frames;
}
@end

@implementation DuneCameraReceiver
- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)sample
           fromConnection:(AVCaptureConnection *)connection {
  const auto arrival = dune::Clock::now();
  CVPixelBufferRef pixels = CMSampleBufferGetImageBuffer(sample);
  @synchronized(self) {
    if (!pixels) {
      frames.Skip();
      return;
    }
    AppleFrame frame;
    frame.pixels.reset(CVPixelBufferRetain(pixels));
    frame.timestamp = CMSampleBufferGetPresentationTimeStamp(sample);
    frames.Push(std::move(frame), { arrival });
  }
}
- (void)captureOutput:(AVCaptureOutput *)output
    didDropSampleBuffer:(CMSampleBufferRef)sample
         fromConnection:(AVCaptureConnection *)connection {
  @synchronized(self) {
    frames.Skip();
  }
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

AVCaptureDevice *FindCamera(std::string_view id) {
  if (id.empty()) {
    return [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
  }
  for (AVCaptureDevice *candidate in VideoInputs()) {
    if (id == Text(candidate.uniqueID)) {
      return candidate;
    }
  }
  return nil;
}

CameraMode DescribeFormat(AVCaptureDeviceFormat *format) {
  const auto size = CMVideoFormatDescriptionGetDimensions(format.formatDescription);
  const auto type = CMFormatDescriptionGetMediaSubType(format.formatDescription);
  auto encoding = CameraPixelFormat::Other;
  switch (type) {
  case kCVPixelFormatType_32BGRA:
    encoding = CameraPixelFormat::Bgra;
    break;
  case kCVPixelFormatType_422YpCbCr8:
    encoding = CameraPixelFormat::Uyvy;
    break;
  case kCVPixelFormatType_422YpCbCr8_yuvs:
    encoding = CameraPixelFormat::Yuyv;
    break;
  case kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange:
  case kCVPixelFormatType_420YpCbCr8BiPlanarFullRange:
    encoding = CameraPixelFormat::Nv12;
    break;
  case kCMVideoCodecType_JPEG:
    encoding = CameraPixelFormat::Mjpeg;
    break;
  }
  return { { static_cast<unsigned>(size.width), static_cast<unsigned>(size.height) }, 0., encoding };
}

struct NativeMode {
  AVCaptureDeviceFormat *format;
  AVFrameRateRange *range;
};

std::expected<std::vector<CameraMode>, Error> Modes(AVCaptureDevice *device,
                                                    std::vector<NativeMode> *native = nullptr) {
  std::vector<CameraMode> result;
  for (AVCaptureDeviceFormat *format in device.formats) {
    if (![format.mediaType isEqual:AVMediaTypeVideo]) {
      continue;
    }
    auto mode = DescribeFormat(format);
    if (!detail::CameraSizeFits(mode.size.x, mode.size.y)) {
      continue;
    }
    for (AVFrameRateRange *range in format.videoSupportedFrameRateRanges) {
      if (!(range.minFrameRate > 0 && range.maxFrameRate >= range.minFrameRate &&
            range.maxFrameRate <= 1000)) {
        continue;
      }
      if (result.size() == 4096) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many camera modes" });
      }
      mode.frameRate = range.maxFrameRate;
      mode.minimumFrameRate = range.minFrameRate == range.maxFrameRate ? 0. : range.minFrameRate;
      result.push_back(mode);
      if (native) {
        native->push_back({ format, range });
      }
    }
  }
  return result;
}

std::expected<void, Error> Configure(AVCaptureSession *session, AVCaptureDevice *device,
                                     const CameraConfig &config) {
  if (!detail::HasCameraPreference(config)) {
    return {};
  }
  std::vector<NativeMode> native;
  auto modes = Modes(device, &native);
  if (!modes) {
    return std::unexpected(modes.error());
  }
  auto choice = detail::ChooseCameraMode(config, *modes);
  if (!choice) {
    return std::unexpected(choice.error());
  }
  const auto &selected = native[choice->index];
  const auto rate = choice->selected.frameRate;
  AVFrameRateRange *range = selected.range;
  const auto duration = rate == range.maxFrameRate   ? range.minFrameDuration
                        : rate == range.minFrameRate ? range.maxFrameDuration
                                                     : CMTimeMakeWithSeconds(1. / rate, 1000000000);
  [session beginConfiguration];
  NSError *error = nil;
  if (![device lockForConfiguration:&error]) {
    [session commitConfiguration];
    return std::unexpected(Error{ ErrorCode::Platform, Text(error.localizedDescription) });
  }
  @try {
    device.activeFormat = selected.format;
    if (config.frameRate) {
      device.activeVideoMinFrameDuration = duration;
      device.activeVideoMaxFrameDuration = duration;
    }
  } @catch (NSException *exception) {
    return std::unexpected(Error{ ErrorCode::Unsupported, Text(exception.reason) });
  } @finally {
    [device unlockForConfiguration];
    [session commitConfiguration];
  }
  return {};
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

  std::uint64_t Dropped() const noexcept override {
    @synchronized(receiver) {
      return receiver->frames.dropped;
    }
  }

  std::expected<CameraControlInfo, Error> Query(CameraControl control) const override {
    @autoreleasepool {
      if (!session.running || !device.connected) {
        return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera disconnected or stopped" });
      }
      bool enabled{};
      switch (control) {
      case CameraControl::AutoFocus:
        if (![device isFocusModeSupported:AVCaptureFocusModeContinuousAutoFocus] ||
            ![device isFocusModeSupported:AVCaptureFocusModeLocked]) {
          return detail::UnsupportedControl();
        }
        enabled = device.focusMode != AVCaptureFocusModeLocked;
        break;
      case CameraControl::AutoExposure:
        if (![device isExposureModeSupported:AVCaptureExposureModeContinuousAutoExposure] ||
            ![device isExposureModeSupported:AVCaptureExposureModeLocked]) {
          return detail::UnsupportedControl();
        }
        enabled = device.exposureMode != AVCaptureExposureModeLocked;
        break;
      case CameraControl::AutoWhiteBalance:
        if (![device isWhiteBalanceModeSupported:AVCaptureWhiteBalanceModeContinuousAutoWhiteBalance] ||
            ![device isWhiteBalanceModeSupported:AVCaptureWhiteBalanceModeLocked]) {
          return detail::UnsupportedControl();
        }
        enabled = device.whiteBalanceMode != AVCaptureWhiteBalanceModeLocked;
        break;
      default:
        return detail::UnsupportedControl();
      }
      return CameraControlInfo{ 0, 1, 1, enabled ? 1. : 0., "switch", true };
    }
  }

  std::expected<void, Error> Write(CameraControl control, double value) override {
    @autoreleasepool {
      NSError *error = nil;
      if (![device lockForConfiguration:&error]) {
        return std::unexpected(Error{ device.connected ? ErrorCode::Platform : ErrorCode::DeviceLost,
                                      Text(error.localizedDescription) });
      }
      @try {
        switch (control) {
        case CameraControl::AutoFocus:
          device.focusMode = value ? AVCaptureFocusModeContinuousAutoFocus : AVCaptureFocusModeLocked;
          break;
        case CameraControl::AutoExposure:
          device.exposureMode =
              value ? AVCaptureExposureModeContinuousAutoExposure : AVCaptureExposureModeLocked;
          break;
        case CameraControl::AutoWhiteBalance:
          device.whiteBalanceMode =
              value ? AVCaptureWhiteBalanceModeContinuousAutoWhiteBalance : AVCaptureWhiteBalanceModeLocked;
          break;
        default:
          return detail::UnsupportedControl();
        }
      } @catch (NSException *exception) {
        return std::unexpected(
            Error{ device.connected ? ErrorCode::Platform : ErrorCode::DeviceLost, Text(exception.reason) });
      } @finally {
        [device unlockForConfiguration];
      }
      return {};
    }
  }

  detail::CameraResult Poll() override {
    @autoreleasepool {
      if (!session.running || !device.connected) {
        return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera disconnected or stopped" });
      }
      detail::CameraQueue<AppleFrame>::Entry next;
      @synchronized(receiver) {
        next = receiver->frames.Pop();
      }
      if (!next.frame.pixels) {
        return std::nullopt;
      }
      stamp = next.stamp;
      if (@available(macOS 12.3, *)) {
        // Compare timestamps in the session's own timebase. Keep callback arrival
        // as a labelled fallback when the native clock has gone away or reset.
        if (auto clock = session.synchronizationClock) {
          const auto now = Clock::now();
          const auto age = CMTimeGetSeconds(CMTimeSubtract(CMClockGetTime(clock), next.frame.timestamp));
          if (age >= 0. && age <= 60.) {
            stamp.time = now - std::chrono::duration_cast<Clock::duration>(Seconds{ age });
            stamp.estimated = false;
          }
        }
      }
      return Convert(next.frame.pixels.get());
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

std::expected<std::vector<CameraMode>, Error> detail::ProbeCamera(std::string_view id) {
  @autoreleasepool {
    auto device = FindCamera(id);
    if (!device) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Requested camera was not found" });
    }
    return Modes(device);
  }
}

std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view id,
                                                                               const CameraConfig &config) {
  @autoreleasepool {
    auto device = FindCamera(id);
    if (!device) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Requested camera was not found" });
    }
    if (auto permission = Authorize(); !permission) {
      return std::unexpected(std::move(permission.error()));
    }

    auto camera = std::make_unique<AppleCamera>();
    camera->queueFrames = std::max(1u, config.queueFrames);
    camera->receiver->frames.capacity = camera->queueFrames;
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
    if (auto configured = Configure(camera->session, device, config); !configured) {
      return std::unexpected(configured.error());
    }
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
    camera->mode = DescribeFormat(device.activeFormat);
    const auto duration = CMTimeGetSeconds(device.activeVideoMinFrameDuration);
    if (std::isfinite(duration) && duration > 0.) {
      camera->mode.frameRate = 1. / duration;
    }
    return camera;
  }
}
} // namespace dune
