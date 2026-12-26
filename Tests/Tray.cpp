#include "Check.hpp"

#include <limits>
#include <type_traits>

#include <Dune/Window/Tray.hpp>

int main() {
  using namespace dune;
  static_assert(std::is_nothrow_move_constructible_v<TrayIcon>);
  static_assert(std::is_nothrow_move_assignable_v<TrayIcon>);
  static_assert(!std::is_copy_constructible_v<TrayIcon>);
  const CommandIcon valid{ { 1, 1 }, { Color::White } };
  const auto reject = [](const CommandIcon &icon, std::string_view text,
                         ErrorCode expected = ErrorCode::InvalidArgument) {
    auto result = TrayIcon::Create(icon, text);
    CHECK(!result && result.error().Code() == expected);
  };
  reject({}, "empty");
  reject({ { 1, 2 }, { Color::Blue } }, "missing pixel");
  reject({ { 257, 1 }, std::vector<Color>(257) }, "too wide");
  reject({ { std::numeric_limits<unsigned>::max(), std::numeric_limits<unsigned>::max() }, { Color::White } },
         "overflow");
  reject(valid, std::string(128, 'x'));
  reject(valid, std::string_view{ "a\0b", 3 });
  reject(valid, "\xC0\x80");
  reject(valid, std::string(127, 'x'), ErrorCode::InvalidState);
  reject({ { 256, 256 }, std::vector<Color>(256 * 256) }, "", ErrorCode::InvalidState);

  const Event click{ 0, EventTrayClick{ 78, MouseButton::Right } };
  CHECK(click.Window() == 0);
  const auto *event = click.GetIf<EventTrayClick>();
  CHECK(event && event->id == 78 && event->button == MouseButton::Right);
}
