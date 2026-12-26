#include <cstdlib>

#include <Dune/GUI/Workspace.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *input, std::size_t count) {
  using namespace dune;
  const std::string_view text{ reinterpret_cast<const char *>(input), count };
  constexpr GUIId panels[]{ 1, 2, 3, 4 };
  if (auto space = RestoreGUIWorkspace(text, panels, { 640, 480 })) {
    auto saved = SaveGUIWorkspace(*space);
    if (!saved) {
      std::abort();
    }
    auto restored = RestoreGUIWorkspace(*saved, panels, { 640, 480 });
    if (!restored || SaveGUIWorkspace(*restored) != saved.value()) {
      std::abort();
    }
  }
  return 0;
}
