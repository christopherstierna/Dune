#include "Browser.hpp"

#include "Peer.hpp"

#ifdef __OBJC__
#import <AppKit/AppKit.h>
#elif defined(_WIN32)
#include <shellapi.h>
#elif defined(DUNE_WINDOW_PORTAL)
#include <gio/gio.h>
#endif

namespace dune {
namespace {
detail::Status Launch(const std::string &url) {
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Open a browser on the window thread with a live window" });
  }
#ifdef __OBJC__
  @autoreleasepool {
    auto *text = [NSString stringWithUTF8String:url.c_str()];
    NSURL *target = text ? [NSURL URLWithString:text] : nil;
    if (!target || ![NSWorkspace.sharedWorkspace URLForApplicationToOpenURL:target]) {
      return detail::Unsupported("Default browser");
    }
    if (![NSWorkspace.sharedWorkspace openURL:target]) {
      return detail::PlatformError("The default browser rejected the URL");
    }
  }
#elif defined(_WIN32)
  const std::wstring target(url.begin(), url.end());
  const auto result = reinterpret_cast<INT_PTR>(
      ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
  if (result == SE_ERR_NOASSOC) {
    return detail::Unsupported("Default browser");
  }
  if (result <= 32) {
    return detail::PlatformError("ShellExecuteW rejected the URL");
  }
#elif defined(DUNE_WINDOW_PORTAL)
  GError *error{};
  if (!g_app_info_launch_default_for_uri(url.c_str(), nullptr, &error)) {
    const bool missing = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED) ||
                         g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
    auto failure = missing ? detail::Unsupported("Default browser")
                           : detail::PlatformError(error ? error->message : "Browser launch failed");
    g_clear_error(&error);
    return failure;
  }
#else
  (void)url;
  return detail::Unsupported("GIO browser service");
#endif
  return {};
}
} // namespace

detail::Status OpenInBrowser(std::string_view url) {
  return detail::DispatchUrl(url, Launch);
}
} // namespace dune
