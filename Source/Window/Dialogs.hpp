#pragma once

#include "Peer.hpp"
#include "Transfer.hpp"

namespace dune::detail {
enum class Dialog { Open, Multiple, Save, Directory };
using DialogPaths = std::vector<std::filesystem::path>;
using DialogResult = std::expected<std::optional<DialogPaths>, Error>;

inline auto DialogLimit() {
  return std::unexpected(Error{ ErrorCode::LimitExceeded, "File dialog selection exceeds the path limit" });
}

// Check native length and aggregate storage before copying each path.
class Selection {
public:
  using PathView = std::basic_string_view<std::filesystem::path::value_type>;

  Status Add(PathView path) {
    if (paths.size() >= MaxDroppedFiles || path.size() > 32767 || path.size() > remaining) {
      return DialogLimit();
    }
    if (path.empty() || path.find(PathView::value_type{}) != PathView::npos) {
      return PlatformError("File dialog returned an invalid path");
    }
    remaining -= path.size();
    paths.emplace_back(path);
    if (!paths.back().is_absolute()) {
      return PlatformError("File dialog returned a relative path");
    }
    return {};
  }

  DialogPaths paths;

private:
  std::size_t remaining = MaxTransferBytes / sizeof(std::filesystem::path::value_type);
};

DialogResult NativeDialog(NativeHandle owner, Dialog kind, const FileDialogOptions &options);
} // namespace dune::detail
