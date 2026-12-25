#include "AudioEndpoints.hpp"

#import <AVFoundation/AVFoundation.h>
#include <future>

namespace dune::detail {
std::expected<void, Error> AuthorizeMicrophone() {
  @autoreleasepool {
    // macOS may terminate a process that asks for access without a usage description.
    NSString *reason = [NSBundle.mainBundle objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"];
    if (![reason isKindOfClass:NSString.class] || !reason.length) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "Add NSMicrophoneUsageDescription to Info.plist" });
    }
    auto status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    if (status == AVAuthorizationStatusNotDetermined) {
      auto response = std::make_shared<std::promise<bool>>();
      auto answer = response->get_future();
      [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                               completionHandler:^(BOOL granted) {
                                 response->set_value(granted);
                               }];
      if (answer.wait_for(std::chrono::seconds{ 60 }) != std::future_status::ready) {
        return std::unexpected(
            Error{ ErrorCode::InvalidState, "Timed out waiting for microphone permission" });
      }
      status = answer.get() ? AVAuthorizationStatusAuthorized : AVAuthorizationStatusDenied;
    }
    if (status != AVAuthorizationStatusAuthorized) {
      return std::unexpected(Error{ ErrorCode::Platform, "Microphone access denied or restricted" });
    }
    return {};
  }
}
} // namespace dune::detail
