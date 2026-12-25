#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string_view>

#include <Dune/Core/Export.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Diagnostic priorities in increasing order.
enum class Severity {
  Debug,   ///< Detailed execution traces.
  Info,    ///< Routine status.
  Warning, ///< Recoverable abnormal condition.
  Error,   ///< Failed operation.
  Off      ///< Disable output.
};

/// Thread-safe, independently configured logger. Callbacks run synchronously on the
/// calling thread and may run concurrently or replace themselves. No real-time guarantees.
class DUNE_CORE_API Logger {
public:
  /// The view is borrowed only for the duration of the call.
  using Callback = std::function<void(Severity, std::string_view)>;
  /// Start with stderr output, filtering Debug by default.
  explicit Logger(Severity threshold = Severity::Info);
  /// Set the minimum accepted severity.
  void SetLevel(Severity threshold) noexcept;
  /// Replace the sink. Empty disables output. In-flight calls retain their current sink.
  void SetCallback(Callback callback);
  /// Forward a message to the active sink. Propagates user callback exceptions.
  void Write(Severity level, std::string_view message) const;

private:
  std::atomic<Severity> threshold;
  mutable std::mutex mutex;
  std::shared_ptr<const Callback> sink;
};
/// @}
} // namespace dune
