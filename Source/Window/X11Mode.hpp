#pragma once

namespace dune::detail {
// RandR's dot clock is in Hz and its scan totals include blanking intervals.
// An interlaced field scans half the lines. Double-scan repeats every line.
[[nodiscard]] constexpr double X11RefreshRate(unsigned long dotClock, unsigned horizontalTotal,
                                              unsigned verticalTotal, bool interlaced,
                                              bool doubleScan) noexcept {
  if (!dotClock || !horizontalTotal || !verticalTotal) {
    return 0;
  }
  const double clocks = static_cast<double>(horizontalTotal) * verticalTotal;
  return static_cast<double>(dotClock) / clocks * (interlaced ? 2 : 1) / (doubleScan ? 2 : 1);
}
} // namespace dune::detail
