#pragma once

#include <string>
#include <utility>

namespace dune {
/// @addtogroup Core
/// @{

/// Category of a recoverable failure. See Error for operation-specific details.
enum class ErrorCode {
  InvalidArgument, ///< Input violates a documented constraint.
  Unsupported,     ///< Requested feature or format is unavailable.
  Io,              ///< Failed to read or write data.
  InvalidData,     ///< Malformed or truncated asset.
  LimitExceeded,   ///< Configured resource limit would be exceeded.
  Platform,        ///< Failure in a native API.
  InvalidState,    ///< Operation is unavailable in the current state.
  DeviceLost       ///< Hardware connection was lost.
};

/// Owned diagnostic returned through std::expected. Safe to retain after resource destruction.
class Error {
public:
  /// Save a category and contextual UTF-8 message.
  Error(ErrorCode code, std::string message) : code(code), message(std::move(message)) {}
  /// Machine-readable condition.
  [[nodiscard]] ErrorCode Code() const noexcept {
    return code;
  }
  /// Description valid until this object is moved from or destroyed.
  [[nodiscard]] const std::string &Message() const noexcept {
    return message;
  }

private:
  ErrorCode code;
  std::string message;
};
/// @}
} // namespace dune
