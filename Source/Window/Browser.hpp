#pragma once

#include <algorithm>
#include <charconv>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

#include <Dune/Window/Commands.hpp>

namespace dune::detail {
inline bool ValidHost(std::string_view host) {
  if (host.empty() || host.size() > 254) {
    return false;
  }
  if (host.starts_with('[') && host.ends_with(']')) {
    in6_addr address{};
    return inet_pton(AF_INET6, std::string(host.substr(1, host.size() - 2)).c_str(), &address) == 1;
  }
  if (host.ends_with('.')) {
    host.remove_suffix(1);
  }
  if (host.size() > 253) {
    return false;
  }
  if (host.find_first_not_of("0123456789.") == host.npos) {
    in_addr address{};
    return inet_pton(AF_INET, std::string(host).c_str(), &address) == 1;
  }
  for (;;) {
    auto part = host.substr(0, host.find('.'));
    if (part.empty() || part.size() > 63 || part.starts_with('-') || part.ends_with('-') ||
        part.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") !=
            part.npos) {
      return false;
    }
    if (part.size() == host.size()) {
      return true;
    }
    host.remove_prefix(part.size() + 1);
  }
}

inline bool ValidUrl(std::string_view url) {
  if (url.size() > 8192 || url.size() < 8 || url.find('\0') != url.npos) {
    return false;
  }
  auto scheme = url.substr(0, url.find(':'));
  const auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; };
  if ((!std::ranges::equal(scheme, std::string_view("http"), {}, lower) &&
       !std::ranges::equal(scheme, std::string_view("https"), {}, lower)) ||
      !url.substr(scheme.size()).starts_with("://")) {
    return false;
  }
  url.remove_prefix(scheme.size() + 3);
  auto host = url.substr(0, url.find_first_of("/?#"));
  url.remove_prefix(host.size());
  if (auto colon = host.rfind(':'); colon != host.npos && !host.ends_with(']')) {
    auto port = host.substr(colon + 1);
    unsigned value{};
    auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), value);
    if (error != std::errc{} || end != port.data() + port.size() || value > 65535 || !value) {
      return false;
    }
    host = host.substr(0, colon);
  }
  if (!ValidHost(host)) {
    return false;
  }
  bool fragment{};
  constexpr std::string_view hex = "0123456789ABCDEFabcdef";
  constexpr std::string_view allowed =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~:/?@!$&'()*+,;=";
  while (!url.empty()) {
    if (url.front() == '%') {
      if (url.size() < 3 || !hex.contains(url[1]) || !hex.contains(url[2])) {
        return false;
      }
      url.remove_prefix(3);
    } else if (url.front() == '#' && !fragment) {
      fragment = true;
      url.remove_prefix(1);
    } else if (allowed.contains(url.front())) {
      url.remove_prefix(1);
    } else {
      return false;
    }
  }
  return true;
}

inline std::expected<void, Error> DispatchUrl(std::string_view url, auto launch) {
  if (!ValidUrl(url)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected an absolute HTTP or HTTPS URL" });
  }
  return launch(std::string(url));
}
} // namespace dune::detail
