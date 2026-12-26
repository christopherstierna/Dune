#include "../Source/Window/Services.hpp"

#include "Check.hpp"

#include <array>
#include <limits>
#include <string>

int main() {
  using namespace dune;
  using namespace dune::detail;
  CHECK(GetSystemAppearance().error().Code() == ErrorCode::InvalidState);
  CHECK(GetNotificationStatus().error().Code() == ErrorCode::InvalidState);
  CHECK(RequestNotificationPermission().error().Code() == ErrorCode::InvalidState);
  CHECK(SendNotification({ "Export", "Finished" }).error().Code() == ErrorCode::InvalidState);

  SystemAppearance before;
  CHECK(!AppearanceChanges(before, before));
  auto checkField = [&](auto member, auto value, AppearanceField field) {
    auto updated = before;
    updated.*member = value;
    CHECK(AppearanceChanges(before, updated) == field);
    CHECK(AppearanceChanges(updated, before) == field);
    before = updated;
  };
  checkField(&SystemAppearance::mode, AppearanceMode::Dark, AppearanceField::Mode);
  checkField(&SystemAppearance::accent, Color::Blue, AppearanceField::Accent);
  checkField(&SystemAppearance::background, Color::Black, AppearanceField::Background);
  checkField(&SystemAppearance::surface, Color::Green, AppearanceField::Surface);
  checkField(&SystemAppearance::text, Color::White, AppearanceField::Text);
  checkField(&SystemAppearance::selection, Color::Red, AppearanceField::Selection);
  checkField(&SystemAppearance::selectedText, Color::White, AppearanceField::SelectedText);
  checkField(&SystemAppearance::highContrast, false, AppearanceField::HighContrast);
  checkField(&SystemAppearance::reducedMotion, true, AppearanceField::ReducedMotion);
  auto after = before;
  after.selectedText = Color::Black;
  after.accent.reset();
  Event appearance{ 0, EventAppearanceChanged{ after, AppearanceChanges(before, after) } };
  after.mode.reset();
  const auto *changed = appearance.GetIf<EventAppearanceChanged>();
  CHECK(changed && changed->appearance.mode == AppearanceMode::Dark);
  CHECK(changed->changed == (Flags{ AppearanceField::SelectedText } | AppearanceField::Accent));

  const std::array image{ Color::Black, Color::Red, Color::White, Color::Blue };
  CHECK(ValidNotification({ "Export 🏜", "完成", image, { 2, 2 } }));
  CHECK(ValidNotification({ std::string(256, 'x'), std::string(4096, 'z') }));
  const auto invalid = [](const Notification &notice) {
    CHECK(SendNotification(notice).error().Code() == ErrorCode::InvalidArgument);
  };
  invalid({ "", "Empty title" });
  invalid({ std::string(257, 'x'), "" });
  invalid({ "Title", std::string(4097, 'x') });
  invalid({ std::string_view{ "a\0b", 3 }, "Body" });
  invalid({ "Title", "\xC0\x80" });
  invalid({ "Title", "", image, { 1, 2 } });
  invalid({ "Title", "", image, { std::numeric_limits<unsigned>::max(), 2 } });
  invalid({ "Title", "", {}, { 0, 1 } });

  int calls{};
  auto submit = [&](NotificationId id) -> NotificationReply {
    ++calls;
    CHECK(id == 73);
    return Submission::Accepted;
  };
  NotificationStatus service;
  CHECK(SubmitNotification(service, 73, submit).error().Code() == ErrorCode::Unsupported);
  service.available = true;
  service.permission = NotificationPermission::Denied;
  auto denied = SubmitNotification(service, 73, submit);
  CHECK(denied && !*denied);
  service.permission = NotificationPermission::NotDetermined;
  CHECK(SubmitNotification(service, 73, submit).error().Code() == ErrorCode::InvalidState);
  CHECK(calls == 0);
  service.permission = NotificationPermission::Allowed;
  CHECK(**SubmitNotification(service, 73, submit) == 73);
  service.permission = NotificationPermission::Unknown;
  CHECK(**SubmitNotification(service, 73, submit) == 73);
  CHECK(calls == 2);
  denied =
      SubmitNotification(service, 73, [](NotificationId) -> NotificationReply { return Submission::Denied; });
  CHECK(denied && !*denied);
  auto failure = SubmitNotification(
      service, 73, [](NotificationId) -> NotificationReply { return PlatformError("Service stopped"); });
  CHECK(!failure && failure.error().Code() == ErrorCode::Platform);
  Event clicked{ 0, EventNotification{ 73, NotificationAction::Activated } };
  CHECK(clicked.Window() == 0 && clicked.GetIf<EventNotification>()->id == 73);
}
