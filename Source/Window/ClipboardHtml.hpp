#pragma once

#include "ClipboardTransfer.hpp"

#include <charconv>
#include <cstdio>

namespace dune::detail::clipboard {
// CF_HTML uses decimal byte offsets from the start of its UTF-8 header.
inline std::expected<std::string, Error> HtmlDocument(std::string_view fragment) {
  constexpr std::string_view prefix = "<html><body><!--StartFragment-->";
  constexpr std::string_view suffix = "<!--EndFragment--></body></html>";
  const auto header = [](char (&out)[160], unsigned start, unsigned end, unsigned first, unsigned last) {
    return std::snprintf(out, sizeof(out),
                         "Version:1.0\r\nStartHTML:%010u\r\nEndHTML:%010u\r\n"
                         "StartFragment:%010u\r\nEndFragment:%010u\r\n",
                         start, end, first, last);
  };
  char buffer[160];
  const auto start = static_cast<unsigned>(header(buffer, 0, 0, 0, 0));
  if (start >= sizeof(buffer) ||
      fragment.size() > MaxTransferBytes - start - prefix.size() - suffix.size() - 1) {
    return Limit();
  }
  const auto first = start + prefix.size();
  const auto last = first + fragment.size();
  header(buffer, start, static_cast<unsigned>(last + suffix.size()), static_cast<unsigned>(first),
         static_cast<unsigned>(last));
  std::string document(buffer);
  document.append(prefix).append(fragment).append(suffix).push_back('\0');
  return document;
}

inline Result HtmlFragment(std::string_view data) {
  const auto header = data.substr(0, 4096);
  auto offset = [&](std::string_view field) {
    auto begin = header.find(field);
    if (begin == header.npos) {
      return header.npos;
    }
    const auto *first = header.data() + begin + field.size();
    const auto *last = header.data() + header.size();
    while (first != last && *first == ' ') {
      ++first;
    }
    std::size_t value{};
    auto [end, error] = std::from_chars(first, last, value);
    return error == std::errc{} && end != last && (*end == '\r' || *end == '\n') ? value : header.npos;
  };
  const auto first = offset("StartFragment:");
  const auto last = offset("EndFragment:");
  if (first > last || last > data.size()) {
    return InvalidData();
  }
  return std::string(data.substr(first, last - first));
}
} // namespace dune::detail::clipboard
