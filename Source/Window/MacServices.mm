#include "MacImage.hpp"
#include "Services.hpp"

#import <AppKit/AppKit.h>
#import <UserNotifications/UserNotifications.h>
#include <array>

// UNUserNotificationCenter may call back on arbitrary queues and after teardown.
// The delegate owns just this session's replies, never a peer or the application FIFO.
@interface DuneNotificationSink : NSObject <UNUserNotificationCenterDelegate> {
  std::array<dune::EventNotification, 256> replies;
  std::size_t count;
}
@property(nonatomic, readonly) NSString *session;
@property(atomic) BOOL requesting;
- (void)queue:(dune::EventNotification)reply;
- (void)drain;
@end

@implementation DuneNotificationSink
- (instancetype)init {
  self = [super init];
  if (self) {
    _session = NSUUID.UUID.UUIDString;
  }
  return self;
}
- (void)queue:(dune::EventNotification)reply {
  @synchronized(self) {
    if (count < replies.size()) {
      replies[count++] = reply;
    }
  }
}
- (void)drain {
  @synchronized(self) {
    for (std::size_t i = 0; i < count; ++i) {
      dune::detail::EmitGlobal(replies[i]);
    }
    count = 0;
  }
}
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
       willPresentNotification:(UNNotification *)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions))completion {
  completion(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList);
}
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
    didReceiveNotificationResponse:(UNNotificationResponse *)response
             withCompletionHandler:(void (^)(void))completion {
  NSDictionary *info = response.notification.request.content.userInfo;
  if ([self.session isEqual:info[@"DuneSession"]] && [info[@"DuneId"] isKindOfClass:NSNumber.class]) {
    const auto action = [response.actionIdentifier isEqual:UNNotificationDismissActionIdentifier]
                            ? dune::NotificationAction::Dismissed
                            : dune::NotificationAction::Activated;
    [self queue:dune::EventNotification{ [info[@"DuneId"] unsignedLongLongValue], action }];
  }
  completion();
}
@end

namespace dune::detail {
namespace {
DuneNotificationSink *sink;

UNUserNotificationCenter *Center() {
  // currentNotificationCenter can assert when used in an unbundled executable.
  NSBundle *bundle = NSBundle.mainBundle;
  if (!bundle.bundleIdentifier.length || ![bundle.bundleURL.pathExtension isEqual:@"app"]) {
    return nil;
  }
  return UNUserNotificationCenter.currentNotificationCenter;
}

bool Wait(dispatch_semaphore_t ready) {
  return dispatch_semaphore_wait(ready, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) == 0;
}

NSString *String(std::string_view value) {
  return value.empty() ? @""
                       : [[NSString alloc] initWithBytes:value.data()
                                                  length:value.size()
                                                encoding:NSUTF8StringEncoding];
}

std::optional<Color> Resolve(NSColor *value) {
  NSColor *rgb = [value colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
  if (!rgb) {
    return std::nullopt;
  }
  return Color{ ToByte(rgb.redComponent), ToByte(rgb.greenComponent), ToByte(rgb.blueComponent),
                ToByte(rgb.alphaComponent) };
}

Status InstallDelegate(UNUserNotificationCenter *center) {
  if (center.delegate) {
    return {};
  }
  // Merge the custom dismissal category with the host's existing registrations.
  dispatch_semaphore_t ready = dispatch_semaphore_create(0);
  __block NSSet<UNNotificationCategory *> *categories;
  [center getNotificationCategoriesWithCompletionHandler:^(NSSet<UNNotificationCategory *> *existing) {
    categories = existing;
    dispatch_semaphore_signal(ready);
  }];
  if (!Wait(ready)) {
    return PlatformError("Cannot read notification categories");
  }
  auto *category =
      [UNNotificationCategory categoryWithIdentifier:@"Dune.Window"
                                             actions:@[]
                                   intentIdentifiers:@[]
                                             options:UNNotificationCategoryOptionCustomDismissAction];
  [center setNotificationCategories:[categories setByAddingObject:category]];
  if (!sink) {
    sink = [[DuneNotificationSink alloc] init];
  }
  center.delegate = sink;
  return {};
}
} // namespace

std::expected<SystemAppearance, Error> NativeAppearance(bool) {
  @autoreleasepool {
    __block SystemAppearance value;
    NSAppearance *appearance = NSApp.effectiveAppearance;
    NSString *name =
        [appearance bestMatchFromAppearancesWithNames:@[ NSAppearanceNameDarkAqua, NSAppearanceNameAqua ]];
    if (name) {
      value.mode = [name isEqual:NSAppearanceNameDarkAqua] ? AppearanceMode::Dark : AppearanceMode::Light;
    }
    [appearance performAsCurrentDrawingAppearance:^{
      value.accent = Resolve(NSColor.controlAccentColor);
      value.background = Resolve(NSColor.windowBackgroundColor);
      value.surface = Resolve(NSColor.textBackgroundColor);
      value.text = Resolve(NSColor.textColor);
      value.selection = Resolve(NSColor.selectedTextBackgroundColor);
      value.selectedText = Resolve(NSColor.selectedTextColor);
    }];
    NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
    value.highContrast = workspace.accessibilityDisplayShouldIncreaseContrast;
    value.reducedMotion = workspace.accessibilityDisplayShouldReduceMotion;
    return value;
  }
}

std::expected<NotificationStatus, Error> NativeNotificationStatus() {
  @autoreleasepool {
    auto *center = Center();
    if (!center) {
      return NotificationStatus{};
    }
    dispatch_semaphore_t ready = dispatch_semaphore_create(0);
    __block UNNotificationSettings *settings;
    [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *result) {
      settings = result;
      dispatch_semaphore_signal(ready);
    }];
    if (!Wait(ready) || !settings) {
      return PlatformError("Cannot read notification settings");
    }
    NotificationStatus service{ .available = true };
    service.activation = service.dismissal = !center.delegate || center.delegate == sink;
    switch (settings.authorizationStatus) {
    case UNAuthorizationStatusAuthorized:
    case UNAuthorizationStatusProvisional:
      service.permission = NotificationPermission::Allowed;
      break;
    case UNAuthorizationStatusDenied:
      service.permission = NotificationPermission::Denied;
      break;
    case UNAuthorizationStatusNotDetermined:
      service.permission = NotificationPermission::NotDetermined;
      service.canRequest = !sink.requesting;
      break;
    default:
      break;
    }
    return service;
  }
}

Status NativeRequestPermission() {
  @autoreleasepool {
    if (!sink) {
      sink = [[DuneNotificationSink alloc] init];
    }
    DuneNotificationSink *session = sink;
    session.requesting = YES;
    [Center() requestAuthorizationWithOptions:UNAuthorizationOptionAlert
                            completionHandler:^(BOOL granted, NSError *error) {
                              const auto action = error     ? NotificationAction::PermissionFailed
                                                  : granted ? NotificationAction::PermissionGranted
                                                            : NotificationAction::PermissionDenied;
                              [session queue:EventNotification{ 0, action }];
                              session.requesting = NO;
                            }];
    return {};
  }
}

NotificationReply NativeNotify(NotificationId identifier, const Notification &notification) {
  @autoreleasepool {
    auto *center = Center();
    if (auto result = InstallDelegate(center); !result) {
      return std::unexpected(result.error());
    }
    auto *content = [[UNMutableNotificationContent alloc] init];
    content.title = String(notification.title);
    content.body = String(notification.body);
    if (sink && center.delegate == sink) {
      content.categoryIdentifier = @"Dune.Window";
      content.userInfo = @{@"DuneSession" : sink.session, @"DuneId" : @(identifier)};
    }
    NSURL *file = nil;
    if (!notification.icon.empty()) {
      NSImage *image = MacImage(notification.icon, notification.size);
      if (!image) {
        return PlatformError("Cannot create notification image");
      }
      NSData *png = [NSBitmapImageRep representationOfImageRepsInArray:image.representations
                                                             usingType:NSBitmapImageFileTypePNG
                                                            properties:@{}];
      file = [NSFileManager.defaultManager.temporaryDirectory
          URLByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingString:@".png"]];
      if (!file || ![png writeToURL:file options:NSDataWritingWithoutOverwriting error:nil]) {
        return PlatformError("Cannot write notification attachment");
      }
      auto *attachment = [UNNotificationAttachment attachmentWithIdentifier:@"Icon"
                                                                        URL:file
                                                                    options:nil
                                                                      error:nil];
      if (!attachment) {
        [NSFileManager.defaultManager removeItemAtURL:file error:nil];
        return PlatformError("Invalid notification attachment");
      }
      content.attachments = @[ attachment ];
    }
    auto *request = [UNNotificationRequest requestWithIdentifier:NSUUID.UUID.UUIDString
                                                         content:content
                                                         trigger:nil];
    dispatch_semaphore_t ready = dispatch_semaphore_create(0);
    __block NSError *failure;
    [center addNotificationRequest:request
             withCompletionHandler:^(NSError *error) {
               failure = error;
               if (file) {
                 [NSFileManager.defaultManager removeItemAtURL:file error:nil];
               }
               dispatch_semaphore_signal(ready);
             }];
    if (!Wait(ready)) {
      return PlatformError("Notification submission timed out");
    }
    if (failure) {
      if ([failure.domain isEqual:UNErrorDomain] && failure.code == UNErrorCodeNotificationsNotAllowed) {
        return Submission::Denied;
      }
      const char *description = failure.localizedDescription.UTF8String;
      return PlatformError(description ? description : "Notification service rejected submission");
    }
    return Submission::Accepted;
  }
}

void PollNativeServices() {
  [sink drain];
}

void ReleaseNativeServices() {
  if (sink) {
    @autoreleasepool {
      auto *center = Center();
      if (center.delegate == sink) {
        center.delegate = nil;
      }
      sink = nil;
    }
  }
}
} // namespace dune::detail
