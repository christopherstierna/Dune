#pragma once

#include "Peer.hpp"

#include <array>
#include <cmath>

namespace dune::detail {
// Small high-contrast shapes for platforms without a corresponding public
// system cursor. The native peer copies the pixels before returning.
inline Status InstallShape(WindowPeer &peer, Cursor shape) {
  constexpr int side = 23;
  std::array<Color, side * side> pixels;
  pixels.fill(Color::Transparent);
  constexpr std::string_view open[]{ "     ##  ##",         "    #  ##  # ##",      " ## #  ##  ##  #",
                                     "#  ##  ##  ##  #",    "#  ##  ##  ##  #",     " #  #  ##  ##  #",
                                     " #  #  ##  ##  #",    " #  #  ##  #   #",     "  #            #",
                                     "  #            # ##", "  #            ##  #", "  #               #",
                                     "  #              #",  "   #            #",    "    #          #",
                                     "     #        #",     "     #        #",      "     ##########" };
  constexpr std::string_view closed[]{ "     ### ###",        "  ###   #   ###",    " #  #   #  #   #",
                                       " #  #   #  #   #",    " #  #   #  #   ###", " #             #  #",
                                       " #                #", " #               #", "  #             #",
                                       "   #           #",    "    #         #",    "    #         #",
                                       "    ###########" };
  constexpr std::string_view help[]{
    "   ######",  "  ########", " ###    ###", " ##      ##", "         ##", "        ###",
    "       ###", "     ####",  "    ###",     "    ##",      "    ##",      "",
    "",           "    ##",     "    ##"
  };
  const auto mark = [&](int x, int y) { pixels[y * side + x] = Color::Black; };
  if (shape == Cursor::Grab || shape == Cursor::Grabbing || shape == Cursor::Help) {
    const std::span<const std::string_view> rows = shape == Cursor::Help ? std::span{ help, std::size(help) }
                                                   : shape == Cursor::Grab
                                                       ? std::span{ open, std::size(open) }
                                                       : std::span{ closed, std::size(closed) };
    const int left = shape == Cursor::Help ? 5 : 2;
    const int top = (side - static_cast<int>(rows.size())) / 2;
    for (std::size_t y = 0; y < rows.size(); ++y) {
      for (std::size_t x = 0; x < rows[y].size(); ++x) {
        if (rows[y][x] == '#') {
          mark(left + static_cast<int>(x), top + static_cast<int>(y));
        } else if (shape != Cursor::Help && x > rows[y].find('#')) {
          pixels[(top + y) * side + left + x] = Color::White;
        }
      }
    }
  } else {
    for (int y = -9; y <= 9; ++y) {
      for (int x = -9; x <= 9; ++x) {
        const auto u = std::abs(x), v = std::abs(y);
        const auto arrow = [](int along, int across) {
          return across <= 1 || (along >= 5 && across <= 9 - along);
        };
        bool ink{};
        if (shape == Cursor::Move) {
          ink = arrow(u, v) || arrow(v, u);
        } else if (shape == Cursor::Wait) {
          ink = (v == 8 && u <= 6) || (v < 8 && (u == std::max(0, v - 1) || (v >= 4 && u < v - 2)));
        } else {
          const int diagonal = shape == Cursor::ResizeNWSE ? y : -y;
          ink = std::abs(x - diagonal) <= 1 || (u >= 3 && v >= 3 && x * diagonal > 0 && (u >= 8 || v >= 8));
        }
        if (ink) {
          mark(x + 11, y + 11);
        }
      }
    }
  }
  for (int i = side + 1; i < side * (side - 1) - 1; ++i) {
    if (pixels[i] == Color::Black) {
      for (const int offset : { -side, side, -1, 1 }) {
        if (!pixels[i + offset].a) {
          pixels[i + offset] = Color::White;
        }
      }
    }
  }
  return peer.SetCustomCursor(pixels, { side, side }, { 11, 11 });
}
} // namespace dune::detail
