#include "../Examples/Renderer/Document.hpp"

#include "Check.hpp"

#include <filesystem>
#include <string>

#include <Dune/Core/Time.hpp>

int main() {
  using namespace dune;
  namespace fs = std::filesystem;
  const std::string note = "Café 東京";
  const auto neverPrompt = []() -> FileDialogResult {
    CHECK(false);
    return std::nullopt;
  };
  // Cancel and keyboard dismissal both arrive as an empty selection.
  CHECK(example::CanClose(note, std::nullopt, neverPrompt) == false);
  CHECK(example::CanClose(note, SaveDecision::Discard, neverPrompt) == true);
  const auto unavailable = std::unexpected(Error{ ErrorCode::Unsupported, "No service" });
  const auto failed = example::CanClose(note, unavailable, neverPrompt);
  CHECK(!failed && failed.error().Code() == ErrorCode::Unsupported);

  FileDialogResult selection = std::nullopt;
  const auto save = [&] { return example::CanClose(note, SaveDecision::Save, [&] { return selection; }); };
  CHECK(save() == false);
  selection = unavailable;
  const auto failedPicker = save();
  CHECK(!failedPicker && failedPicker.error().Code() == ErrorCode::Unsupported);

  const auto root =
      fs::temp_directory_path() / ("DuneDocument-" + std::to_string(Clock::now().time_since_epoch().count()));
  CHECK(fs::create_directory(root));
  const auto occupied = root / "Occupied";
  CHECK(fs::create_directory(occupied));
  const auto file = occupied / "Note.txt";
  CHECK(WriteText(file, "previous"));
  selection = occupied; // Atomic replacement of a nonempty directory must fail.
  const auto failedWrite = save();
  CHECK(!failedWrite && failedWrite.error().Code() == ErrorCode::Io);
  CHECK(ReadText(file) == "previous");
  selection = file;
  CHECK(save() == true);
  CHECK(ReadText(file) == "Café 東京");
  CHECK(example::CanClose("", SaveDecision::Save, [&] { return selection; }) == true);
  CHECK(ReadText(file) == "");
  CHECK(fs::remove(file));
  CHECK(fs::remove(occupied));
  CHECK(fs::remove(root));
}
