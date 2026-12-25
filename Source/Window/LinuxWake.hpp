#pragma once

#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <unistd.h>

namespace dune::detail {
// Keep the descriptors independent of display lifetime. Workers can safely
// finish posting while a window is being destroyed on the main thread.
class WakePipe {
public:
  static WakePipe &Instance() {
    static WakePipe pipe;
    return pipe;
  }

  WakePipe(const WakePipe &) = delete;
  WakePipe &operator=(const WakePipe &) = delete;

  int Reader() const noexcept {
    return descriptors[0];
  }

  void Signal() const noexcept {
    // A full pipe already has a pending wake.
    while (write(descriptors[1], "w", 1) < 0 && errno == EINTR) {
    }
  }

  void Drain() const noexcept {
    char bytes[128];
    ssize_t count{};
    do {
      // The constructor enforces O_NONBLOCK. The display's weak_ptr::lock()
      // obtains shared ownership and does not hold a mutex across this read.
      // NOLINTNEXTLINE(clang-analyzer-unix.BlockInCriticalSection)
      count = read(Reader(), bytes, sizeof(bytes));
    } while (count > 0 || (count < 0 && errno == EINTR));
  }

private:
  WakePipe() {
    if (pipe(descriptors) < 0) {
      throw std::runtime_error("Could not create the window event pipe");
    }
    for (const int descriptor : descriptors) {
      if (fcntl(descriptor, F_SETFL, O_NONBLOCK) < 0 || fcntl(descriptor, F_SETFD, FD_CLOEXEC) < 0) {
        Close();
        throw std::runtime_error("Could not configure the window event pipe");
      }
    }
  }

  ~WakePipe() {
    Close();
  }

  void Close() const noexcept {
    close(descriptors[0]);
    close(descriptors[1]);
  }

  int descriptors[2]{};
};
} // namespace dune::detail
