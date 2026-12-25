#include <cstdio>
#include <utility>

#include <Dune/Core/Log.hpp>

namespace dune {
Logger::Logger(Severity threshold) : threshold(threshold) {
  SetCallback([](Severity, std::string_view message) {
    std::fwrite(message.data(), 1, message.size(), stderr);
    std::fputc('\n', stderr);
  });
}

void Logger::SetLevel(Severity level) noexcept {
  threshold.store(level, std::memory_order_relaxed);
}

void Logger::SetCallback(Callback callback) {
  auto replacement = callback ? std::make_shared<const Callback>(std::move(callback)) : nullptr;
  std::lock_guard lock{ mutex };
  sink.swap(replacement);
}

void Logger::Write(Severity level, std::string_view message) const {
  if (level == Severity::Off || level < threshold.load(std::memory_order_relaxed)) {
    return;
  }
  std::shared_ptr<const Callback> callback;
  {
    std::lock_guard lock{ mutex };
    callback = sink;
  }

  if (callback) {
    (*callback)(level, message);
  }
}
} // namespace dune
