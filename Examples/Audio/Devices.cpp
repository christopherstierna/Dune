#include <chrono>
#include <iostream>
#include <string_view>
#include <thread>

#include <Dune/Audio.hpp>

namespace {
std::string_view Label(dune::AudioDeviceChangeKind kind) {
  using enum dune::AudioDeviceChangeKind;
  switch (kind) {
  case Connected:
    return "Connected";
  case Disconnected:
    return "Disconnected";
  case DefaultChanged:
    return "Default changed";
  case CapabilitiesChanged:
    return "Capabilities changed";
  }
  return "Unknown";
}

void Print(const dune::AudioDeviceChange &change) {
  const auto &device = change.device;
  std::cout << Label(change.kind) << (change.input ? " input  " : " output ") << device.name
            << (device.isDefault ? "  [default]" : "") << "\n  ID " << device.id << '\n';
  if (device.sampleRate) {
    std::cout << "  Current rate " << device.sampleRate << " Hz\n";
  }
  for (const auto &format : device.formats) {
    std::cout << "  ";
    if (format.minimumRate) {
      std::cout << format.minimumRate;
      if (format.maximumRate != format.minimumRate) {
        std::cout << " to " << format.maximumRate;
      }
      std::cout << " Hz";
    } else {
      std::cout << "Unspecified rate";
    }
    if (format.channels) {
      std::cout << "  " << format.channels << " channel(s)";
    }
    std::cout << '\n';
  }
}
} // namespace

int main(int argc, char **argv) {
  using namespace std::chrono_literals;
  const bool watch = argc == 2 && std::string_view{ argv[1] } == "--watch";
  if (argc > 1 && !watch) {
    std::cerr << "Run DuneAudioDevices [--watch]\n";
    return 1;
  }
  dune::AudioDeviceMonitor monitor;
  do {
    const auto changes = monitor.Refresh();
    if (!changes) {
      std::cerr << changes.error().Message() << '\n';
      return 1;
    }
    for (const auto &change : *changes) {
      Print(change);
    }
    if (!watch || !changes->empty()) {
      std::cout << monitor.Inputs().size() << " input(s), " << monitor.Outputs().size() << " output(s)\n"
                << std::flush;
    }
    if (watch) {
      std::this_thread::sleep_for(1s);
    }
  } while (watch);
}
