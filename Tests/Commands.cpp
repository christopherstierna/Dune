#include "../Source/Window/Browser.hpp"
#include "../Source/Window/CommandModel.hpp"
#include "Check.hpp"

#include <array>

int main() {
  using namespace dune;
  using namespace dune::detail;
  const auto primary = Shortcut{ Key::S, Modifier::Primary };
  const std::array global{ Command{ 9, "Global", primary }, Command{ 10, "Other" } };
  std::array local{ Command{ 1, "Save", primary },
                    Command{ 2, "Physical", Shortcut{ PhysicalKey::W, Modifier::Primary } } };
  CHECK(ValidCommands(local, false));
  EventKey key{ 13, 's', Modifier::Primary, true, false, Key::S, PhysicalKey::W };
  CHECK(ResolveShortcut(local, global, key) == &local[0]);
  key.repeated = true;
  CHECK(!ResolveShortcut(local, global, key)->shortcut->allowRepeat);
  key.key = Key::Z;
  CHECK(ResolveShortcut(local, global, key) == &local[1]);
  key.key = Key::S;
  local[0].enabled = false;
  CHECK(!ResolveShortcut(local, global, key)->enabled);
  local[0].shortcut = Shortcut{ Key::O, Modifier::Primary };
  key.physical = PhysicalKey::S;
  CHECK(ResolveShortcut(local, global, key) == &global[0]);
  local[0].id = 9;
  CHECK(!ResolveShortcut(local, global, key));
  key.pressed = false;
  CHECK(!ResolveShortcut({}, global, key));
  local[0].id = 2;
  CHECK(!ValidCommands(local, false));
  local[0].id = 1;
  local[0].checked = local[1].checked = true;
  local[0].radioGroup = local[1].radioGroup = 3;
  CHECK(!ValidCommands(local, false));
  local[0].checked = false;
  local[1].role = CommandRole::About;
  CHECK(!ValidCommands(local, false) && ValidCommands(local, true));
  local[0].icon.size = { 65, 1 };
  CHECK(!ValidCommands(local, true));
  local[0].icon = {};
  local[0].shortcut = Shortcut{};
  CHECK(!ValidCommands(local, true));
  CHECK(!CommandLabel("A\n") && !CommandLabel("\xFF") && !CommandLabel(std::string(257, 'x')));
  const auto valid = [&](const Menu &menu) {
    std::size_t remaining = 512;
    return ValidItems(menu, local, global, 1, remaining);
  };
  CHECK(valid({ { 0, "File", { { 1 }, {}, { 9 } } } }));
  CHECK(!valid({ { 0, "Empty" } }) && !valid({ { 0, "", { { 9 } } } }) && !valid({ { 3 } }));
  CHECK(!valid({ { 1, "Mixed" } }) && !valid(Menu(513)));
  Menu deep{ { 1 } };
  for (int i = 0; i < 7; ++i) {
    deep = { { 0, "Level", deep } };
  }
  CHECK(valid(deep) && !valid({ { 0, "Too deep", deep } }));
  CHECK(SetApplicationCommands(global).error().Code() == ErrorCode::InvalidState);
  CHECK(InvokeApplicationCommand(9).error().Code() == ErrorCode::InvalidState);

  const std::string url = "https://example.org:443/guide?q=hello%20world&lang=en#api";
  unsigned launches{};
  const auto launch = [&](const std::string &received) -> std::expected<void, Error> {
    CHECK(received == url);
    ++launches;
    return {};
  };
  CHECK(DispatchUrl(url, launch));
  CHECK(ValidUrl("HTTP://[::1]:8080/") && ValidUrl("http://127.0.0.1/") && ValidUrl("https://localhost"));
  for (auto bad : { "",
                    "/",
                    "http:/x",
                    "file:///etc",
                    "https://",
                    "https:///path",
                    "ftp://example.org",
                    "https://bad host/",
                    "https://user@host/",
                    "http://.host",
                    "http://host..test",
                    "http://-test",
                    "http://[xyz]",
                    "http://999.256.4.2/",
                    "http://host:",
                    "http://host:65536",
                    "http://host/-\r",
                    "https://host/\\other",
                    "http://host/%FF%XY",
                    "http://host/#x#y",
                    "https://host/\"arg\"",
                    "https://host/%" }) {
    CHECK(DispatchUrl(bad, launch).error().Code() == ErrorCode::InvalidArgument);
    CHECK(OpenInBrowser(bad).error().Code() == ErrorCode::InvalidArgument);
  }
  CHECK(!DispatchUrl(url + '\0' + "abc", launch) && !DispatchUrl(url + std::string(8192, 'x'), launch));
  CHECK(launches == 1);
  for (auto code : { ErrorCode::Unsupported, ErrorCode::Platform }) {
    auto rejected =
        DispatchUrl(url, [code](const auto &) { return std::unexpected(Error{ code, "rejected" }); });
    CHECK(!rejected && rejected.error().Code() == code);
  }
}
