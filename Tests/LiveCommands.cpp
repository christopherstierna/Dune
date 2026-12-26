#include "Check.hpp"

#include <array>
#include <limits>
#include <thread>

#include <Dune/Window.hpp>

int main() {
  using namespace dune;
  const WindowConfig config{ .visible = WindowBackendName() == "Wayland" };
  Window one{ config };
  const auto large = CommandId{ 1 } << 49;
  std::array commands{ Command{ large, "Save", Shortcut{ Key::S, Modifier::Primary } },
                       Command{ 2, "Disabled", {}, false } };
  const std::array global{ Command{ 10, "Help" },
                           Command{ .id = 11, .label = "Quit", .role = CommandRole::Quit } };
  const Menu bar{ { 0, "File", { { large }, { 2 }, {}, { 10 }, { 11 } } } };
  CHECK(SetApplicationCommands(global));
  CHECK(one.SetCommands(commands));
  CHECK(!one.SetMenuBar({ { large } }));
  CHECK(!one.ShowContextMenu({}, {}));
  CHECK(!one.ShowContextMenu({ { large } }, { std::numeric_limits<float>::quiet_NaN(), 0 }));
  const auto attached = one.SetMenuBar(bar);
  if (one.Capabilities().menuBar) {
    CHECK(attached);
    CHECK(!one.SetCommands({}) && !SetApplicationCommands({}));
    commands[0].label = "Save now";
    CHECK(one.SetCommands(commands));
  } else {
    CHECK(!attached && attached.error().Code() == ErrorCode::Unsupported);
  }
  if (!one.Capabilities().contextMenu) {
    CHECK(one.ShowContextMenu({ { large } }, {}).error().Code() == ErrorCode::Unsupported);
  }
  Window moved{ std::move(one) };
  CHECK(moved.IsOpen());
  CHECK(moved.InvokeCommand(2).error().Code() == ErrorCode::InvalidState);
  CHECK(moved.InvokeCommand(42).error().Code() == ErrorCode::InvalidArgument);
  std::thread worker([&] {
    CHECK(!moved.InvokeCommand(large) && !SetApplicationCommands(global) && !moved.SetMenuBar(bar));
  });
  worker.join();
  {
    Window two{ config };
    CHECK(two.SetCommands(commands));
    CHECK(two.InvokeCommand(large));
    CHECK(moved.InvokeCommand(large));
    CHECK(moved.InvokeCommand(10));
    CHECK(InvokeApplicationCommand(11));
  }
  int seen{};
  while (auto event = PollEvent()) {
    if (const auto *command = event.GetIf<EventCommand>()) {
      if (!seen) {
        CHECK(command->id == large && event.Window() == moved.Id());
      } else {
        CHECK(seen == 1 && command->id == 10 && !event.Window());
      }
      ++seen;
    } else if (event.IsType<EventQuit>()) {
      CHECK(seen == 2 && !event.Window());
      ++seen;
    }
  }
  CHECK(seen == 3);
  if (attached) {
    CHECK(moved.SetMenuBar({}));
  }
  CHECK(moved.SetCommands({}) && SetApplicationCommands({}));
}
