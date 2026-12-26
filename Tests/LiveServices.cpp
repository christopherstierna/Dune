#include "Check.hpp"

#include <thread>

#include <Dune/Window.hpp>

int main() {
  using namespace dune;
  for (int attempt = 0; attempt < 2; ++attempt) {
    Window window{ WindowConfig{ .title = "Desktop services", .visible = WindowBackendName() == "Wayland" } };
    auto appearance = GetSystemAppearance();
#if defined(__APPLE__) || defined(_WIN32)
    CHECK(appearance && appearance->background && appearance->text && appearance->selection);
#else
    CHECK(appearance || appearance.error().Code() == ErrorCode::Unsupported ||
          appearance.error().Code() == ErrorCode::Platform);
#endif
    const auto service = GetNotificationStatus();
    CHECK(service || service.error().Code() == ErrorCode::Platform);
    if (service && !service->available) {
      CHECK(!service->activation && !service->dismissal && !service->canRequest);
    }
    std::thread worker([] {
      CHECK(GetSystemAppearance().error().Code() == ErrorCode::InvalidState);
      CHECK(GetNotificationStatus().error().Code() == ErrorCode::InvalidState);
      CHECK(RequestNotificationPermission().error().Code() == ErrorCode::InvalidState);
      CHECK(SendNotification({ "No", "Submission" }).error().Code() == ErrorCode::InvalidState);
    });
    worker.join();
    while (auto event = PollEvent()) {
      CHECK(!event.IsType<EventNotification>());
    }
  }
  CHECK(GetSystemAppearance().error().Code() == ErrorCode::InvalidState);
}
