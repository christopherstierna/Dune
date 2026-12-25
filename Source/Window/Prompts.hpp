#pragma once

#include "Peer.hpp"

namespace dune::detail {
inline constexpr std::size_t MaxInputBytes = 4096;

enum class MessageKind { Information, Warning, Error, Question };

// Backends work only with positions in this span. Caller IDs never enter native ID spaces.
struct Choice {
  MessageKind kind;
  const MessageOptions &options;
  std::span<const DialogButton> buttons;
  std::size_t defaultIndex;
  std::optional<std::size_t> cancelIndex;
};

DialogSelection<std::size_t> NativeChoice(NativeHandle owner, const Choice &choice);
DialogSelection<std::string> NativeInput(NativeHandle owner, const MessageOptions &options,
                                         std::string_view initial, bool password);
DialogSelection<Color> NativeColor(NativeHandle owner, Color initial);
std::expected<ProgressState, Error> PollProgress(const ProgressCallback &poll);
std::expected<bool, Error> NativeProgress(NativeHandle owner, const MessageOptions &options,
                                          const ProgressCallback &poll);
DialogSelection<PrintSettings> NativePrint(NativeHandle owner);
} // namespace dune::detail
