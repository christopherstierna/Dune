#include <array>
#include <exception>
#include <iostream>

#include <Dune/Window.hpp>

namespace {
void PrintAppearance(const dune::SystemAppearance &value) {
  const auto flag = [](std::optional<bool> preference) {
    return !preference ? "unknown" : *preference ? "on" : "off";
  };
  std::cout << (!value.mode                                 ? "Unspecified mode"
                : *value.mode == dune::AppearanceMode::Dark ? "Dark"
                                                            : "Light")
            << ", high contrast " << flag(value.highContrast) << ", reduced motion "
            << flag(value.reducedMotion) << '\n';
  const auto color = [](const char *name, std::optional<dune::Color> role) {
    std::cout << "  " << name << ' ';
    if (role) {
      std::cout << +role->r << ' ' << +role->g << ' ' << +role->b << ' ' << +role->a;
    } else {
      std::cout << "unknown";
    }
    std::cout << '\n';
  };
  color("accent", value.accent);
  color("background", value.background);
  color("surface", value.surface);
  color("text", value.text);
  color("selection", value.selection);
  color("selected text", value.selectedText);
  std::cout.flush();
}

void PrintStatus() {
  using namespace dune;
  auto service = GetNotificationStatus();
  if (!service) {
    std::cerr << service.error().Message() << '\n';
  } else if (!service->available) {
    std::cout << "No notification service available\n";
  } else {
    switch (service->permission) {
    case NotificationPermission::Unknown:
      std::cout << "Authorization unknown\n";
      break;
    case NotificationPermission::Allowed:
      std::cout << "Notifications allowed\n";
      break;
    case NotificationPermission::Denied:
      std::cout << "Notifications disabled in settings\n";
      break;
    case NotificationPermission::NotDetermined:
      std::cout << "Press P to request permission\n";
      break;
    }
    std::cout << "Activation events " << service->activation << ", dismissal events " << service->dismissal
              << '\n';
  }
  std::cout.flush();
}

void Notify() {
  std::array<dune::Color, 32 * 32> pixels;
  pixels.fill({ 15, 103, 135 });
  for (int x = 6; x <= 25; ++x) {
    int y = x < 13 ? x + 8 : 34 - x;
    for (int i = 0; i < 3; ++i) {
      pixels[(y + i) * 32 + x] = dune::Color::White;
    }
  }
  const auto result =
      dune::SendNotification({ "Export complete", "Example.pdf is ready.", pixels, { 32, 32 } });
  if (!result) {
    std::cerr << result.error().Message() << '\n';
  } else if (!*result) {
    std::cout << "Permission denied\n";
  } else {
    std::cout << "Submission accepted with ID " << **result << '\n';
  }
}
} // namespace

int main() try {
  using namespace dune;
  Window window{ "Services | P requests permission, N sends an example, Escape closes", 720, 320 };
  if (auto snapshot = GetSystemAppearance()) {
    PrintAppearance(*snapshot);
  } else {
    std::cerr << snapshot.error().Message() << '\n';
  }
  PrintStatus();
  while (auto event = WaitEvent()) {
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    if (auto *change = event.GetIf<EventAppearanceChanged>()) {
      PrintAppearance(change->appearance);
    }
    if (auto *notice = event.GetIf<EventNotification>()) {
      if (notice->id) {
        std::cout << "Notice " << notice->id
                  << (notice->action == NotificationAction::Activated ? " activated\n" : " dismissed\n");
      } else {
        if (notice->action == NotificationAction::PermissionFailed) {
          std::cerr << "Permission request failed\n";
        }
        PrintStatus();
      }
    }
    if (auto *key = event.GetIf<EventKey>(); key && key->pressed && !key->repeated) {
      if (key->key == Key::Escape) {
        break;
      }
      if (key->key == Key::P) {
        if (auto result = RequestNotificationPermission(); !result) {
          std::cerr << result.error().Message() << '\n';
        }
      }
      if (key->key == Key::N) {
        Notify();
      }
    }
    std::cout.flush();
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
