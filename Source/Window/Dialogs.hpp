#pragma once

#include "Peer.hpp"
#include "Transfer.hpp"

namespace dune::detail {
// A modal native loop can reenter application code, including a progress callback.
struct DialogScope {
  explicit DialogScope(const Window &owner) : active(IsWindowThread() && !busy && owner.IsOpen()) {
    if (active) {
      busy = true;
    }
  }
  ~DialogScope() {
    if (active) {
      busy = false;
    }
  }
  DialogScope(const DialogScope &) = delete;
  DialogScope &operator=(const DialogScope &) = delete;
  const bool active;

private:
  static inline thread_local bool busy{};
};

inline auto DialogStateError() {
  return std::unexpected(Error{ ErrorCode::InvalidState,
                                "Dialogs require a live owner on the window thread and no active dialog" });
}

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
