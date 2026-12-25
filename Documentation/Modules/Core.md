# Core services

Link `Dune::Core` and include `<Dune/Core.hpp>` or the individual headers. Core has no global initialization or shutdown sequence and no display or audio dependencies. [Values and animation](Values.md) covers vectors, geometry, transforms, colors, interpolation and timelines. Use [TextBuffer](TextBuffer.md) for UTF-8 editing, navigation and undo without a window.

## Time

[Time.hpp](../../Include/Dune/Core/Time.hpp) uses a monotonic clock. `Seconds` is a floating-point chrono duration. `Stopwatch::Elapsed` is cumulative and `Restart` returns the previous interval. A `FrameTimer` tracks successive calls to `Tick`. The time includes work, stalls and optional sleeping.

```cpp
dune::FrameTimer timer{ 120 };
dune::Stopwatch session;

// Once per frame, on the loop thread
const double dt = timer.Tick().count();
const double fps = timer.FramesPerSecond();
const auto total = session.Elapsed();
```

The first interval starts at construction. The returned rate is instantaneous. A cap of zero disables sleeping. The scheduler may wake late. A missed budget starts the following frame at the actual wake time. Handle unusually long pauses before integrating motion. A presentation backend that already blocks may make an additional cap redundant. The implementation is in [Time.cpp](../../Source/Core/Time.cpp).

### Fixed-step simulation

Include [`<Dune/Core/Time.hpp>`](../../Include/Dune/Core/Time.hpp) and link `Dune::Core`. Use a [FixedStepAccumulator](../Reference/Core/Time.md#fixedstepaccumulator) to decouple simulation updates from rendering. Pass `FrameTimer::Tick()` once per display frame, or supply recorded intervals for a replay. Retain the previous and current states so a renderer can interpolate between them.

```cpp
#include <chrono>
#include <iostream>

#include <Dune/Core/Time.hpp>

int main() {
  using namespace std::chrono_literals;
  dune::FixedStepAccumulator simulation{ 10ms, 4, 100ms };
  double previous = 0;
  double current = 0;
  for (const auto elapsed : { 8ms, 17ms, 250ms }) {
    const auto frame = simulation.Advance(elapsed);
    for (unsigned i = 0; i < frame.steps; ++i) {
      previous = current;
      current += 100 * simulation.Step().count();
    }
    const auto x = previous + (current - previous) * frame.interpolation;
    std::cout << frame.steps << " steps, display x = " << x << '\n';
  }
}
```

This prints 0, 2 and 4 steps with displayed positions 0, 1.5 and 5.5. On the last frame the elapsed cap discards 150 ms, then the step budget drops another 60 ms. `frame.dropped` reports the combined 210 ms in scaled time. Only 5 ms carries over. Interpolation blends from the previous state to the current one and intentionally displays up to one step behind. The defaults are 60 updates per second, at most eight updates per call and a 250 ms cap.

The accumulator and [Timer](../Reference/Core/Time.md#timer) both use elapsed durations supplied by the caller. `SetPaused(true)` ignores future intervals until `SetPaused(false)`. Continue sampling the real clock during a pause so the first interval on resume excludes paused time. `SetTimeScale(0.5)` halves future input before clamping. Zero freezes progress. `Reset()` clears progress while keeping the speed and pause state. Synchronize shared mutation.

A countdown such as `dune::Timer finish{ 1s }` returns 1 from `Advance` on expiration and 0 thereafter until reset. With `dune::Timer pulse{ 250ms, dune::TimerMode::Repeating }`, advancing 800 ms returns 3 and leaves 200 ms to the next pulse. Choose whether to advance once per frame for wall-time effects or once per completed step for simulated effects. Repeating timers report all expirations as a count. Bound any work that consumes that count after a stall.

Durations and speed factors must be finite and nonnegative. Timer periods, fixed steps, elapsed caps and step budgets must be positive. Invalid values throw `std::invalid_argument`. Overflow during scaling or counting timer expirations throws `std::overflow_error` and leaves progress unchanged. Intervals use floating-point seconds. Extremely large cycle counts have limited precision. To avoid delaying ordinary decimal intervals by a frame, both clocks compensate for rounding at a whole period. The snap tolerance grows with the number of cycles since the last exact boundary, up to 0.00000001 of one period.

### Frame statistics

Call `FrameStatistics::Add` with each **unscaled** frame interval, including time spent waiting for presentation. The [statistics window](../Reference/Core/Time.md#framestatistics) keeps the last 120 samples by default. Choose a capacity from 1 to 65,536. Recording replaces the oldest sample in constant time once the window fills.

* `AverageFramesPerSecond()` divides frame count by total seconds, returning zero if no time elapsed. A 10 ms frame followed by a 30 ms frame gives 50 fps.
* `Percentile(95)` gives the nearest-rank 95th percentile of the retained durations. Zero selects the minimum, 100 the maximum. Empty history returns `std::nullopt`. Query percentiles when reporting statistics since each query makes a temporary copy. `Clear()` starts a fresh window.

Run [Simulation](../../Examples/Core/Simulation.cpp) without a display or sleeping.

```sh
cmake --preset core
cmake --build --preset core --target DuneCoreSimulation
Build/Presets/core/Examples/DuneCoreSimulation
```

The example replays one second at 125 and 50 fps. Both runs reach position 100 with four pulses. If two replays diverge, compare the sums of elapsed intervals and inspect `dropped` before assuming they covered the same amount of simulation time. See the [synthetic timing tests](../../Tests/Timing.cpp) for boundary and stall cases.

## Diagnostics and failure

`Error` owns its code and message. Use `Code()` for decisions and `Message()` for display. Empty values such as an idle event poll or a missing geometric inverse are expected outcomes. Operational errors use `std::expected`. Constructors throw if a valid object cannot be established. Invalid inputs to non-result value operations can throw `std::invalid_argument` and illegal transitions can throw `std::logic_error`. An allocation failure may propagate as `std::bad_alloc`. Destructors never report errors through exceptions. Inspect results before accessing them.

```cpp
dune::Logger logger{ dune::Severity::Warning };
logger.SetCallback([](dune::Severity, std::string_view message) {
  std::cerr << message << '\n';
});
logger.Write(dune::Severity::Warning, "Using a smaller viewport");
```

The [logger](../../Source/Core/Log.cpp) owns its callback. Each call checks the atomic threshold, takes a shared reference under a mutex and invokes the sink after releasing the mutex. A sink can replace itself. In-flight invocations can overlap, so synchronize any captured mutable state. A message view lasts only during the call. Exceptions from custom sinks propagate. Avoid all logging from a real-time audio callback. The library imposes no process-wide log handler.

`Flags<E>` requires a scoped enumeration whose values are bit masks. Combine flags with `Flags{ first } | second`. Test with `Contains`, clear with `Set(flag, false)`. The generated `Core/Version.hpp` exposes the configured platform, version string and numeric components for compile-time checks. Extend these services only when the behavior belongs in the shared foundation. [Core tests](../../Tests/Core.cpp) cover timing, concurrency, callback replacement and flag combinations.

## Find a settings directory

[System.hpp](../../Include/Dune/Core/System.hpp) provides `ApplicationDirectory(folder, identifier)` and `SystemPath(location)`. Both return an owned `std::filesystem::path` or `Error`. Lookup leaves the filesystem untouched. The application decides when to create a missing directory.

Build the [settings example](../../Examples/Core/Settings.cpp) with Core alone. Running it prints the absolute file path. Passing `--save` creates the directory, replaces the example's `Settings.txt` and prints `theme=light` from the saved file.

```sh
cmake --preset core
cmake --build --preset core --target DuneCoreSettings
Build/Presets/core/Examples/DuneCoreSettings
```

Choose one stable UTF-8 path component for the identifier, such as `org.example.Editor`. Dune rejects empty names, names longer than 255 bytes, ASCII controls, NUL, path separators, Windows reserved punctuation and device names, and a final space or dot. This excludes `.` and `..`. The table shows paths relative to each user's conventional storage directories, with `id` standing for that identifier.

| `ApplicationFolder` | macOS user Library | Windows known folders | Linux default under home | Linux override |
| --- | --- | --- | --- | --- |
| `Configuration` | Application Support/id/Configuration | RoamingAppData/id | .config/id | `XDG_CONFIG_HOME` |
| `Data` | Application Support/id/Data | LocalAppData/id/Data | .local/share/id | `XDG_DATA_HOME` |
| `Cache` | Caches/id | LocalAppData/id/Cache | .cache/id | `XDG_CACHE_HOME` |
| `State` | Application Support/id/State | LocalAppData/id/State | .local/state/id | `XDG_STATE_HOME` |

`SystemLocation` covers `Home`, `Temporary`, `Documents`, `Downloads`, `Executable` and `Resources`. Executable returns the file itself. Resources selects the main application bundle's resources on macOS and the executable directory for ordinary command-line programs, Windows and Linux. macOS uses the current user's Foundation locations, including sandbox redirection. Windows uses known folders. A Linux executable query requires `/proc/self/exe`.

Linux ignores empty and relative XDG overrides. Home comes from an absolute `HOME` or the account database. Dune reads up to 64 KiB of UTF-8 from `user-dirs.dirs` in the XDG configuration directory. It accepts quoted absolute and `$HOME` paths in `XDG_DOCUMENTS_DIR` and `XDG_DOWNLOAD_DIR`. Missing settings default to `Documents` and `Downloads` under home. Dune never runs a shell.

Invalid arguments return `InvalidArgument`. An unresolved native location returns `Platform`. Inaccessible paths or non-directory prefixes return `Io`. An absent app or user content directory is allowed when an ancestor is accessible. An oversized or malformed user directory file can return `LimitExceeded` or `InvalidData`. Verify writes separately and synchronize environment changes with all lookups.

## Read and replace files

[File.hpp](../../Include/Dune/Core/File.hpp) accepts native paths, including results from file dialogs. `ReadText` returns an owned UTF-8 string and `ReadBytes` an owned `std::vector<std::byte>`. The second argument is an inclusive byte limit, 64 MiB by default. Dune checks file size where available and checks each block before appending, including when a file grows. A zero limit accepts only empty files. `WriteText` and `WriteBytes` borrow their inputs for the duration of the call and return `std::expected<void, dune::Error>`.

```cpp
// Include <Dune/Core.hpp> and <iostream>. The parent directory must already exist.
void CopySettings(const std::filesystem::path &source, const std::filesystem::path &target) {
  const auto text = dune::ReadText(source, 4096);
  if (!text) {
    std::cerr << text.error().Message() << '\n';
    return;
  }
  if (auto result = dune::WriteText(target, *text, dune::WriteMode::Atomic); !result) {
    std::cerr << result.error().Message() << '\n';
  }
}
```

* Both text operations preserve UTF-8 bytes, including BOM, line endings and embedded U+0000. Invalid UTF-8 returns `InvalidData` and text validation precedes opening a file for output. Use the byte operations for arbitrary data.
* Empty and NUL-containing paths return `InvalidArgument`. Oversized input returns `LimitExceeded`. Opening, reading, writing, closing or replacing a file can fail with `Io`. These calls are synchronous. Keep them out of audio callbacks and synchronize access to the same file.
* `WriteMode::Direct` is the default and may leave a partially written file. `WriteMode::Atomic` creates an exclusive sibling and closes it before requesting a same-directory rename. A failed replacement leaves the old destination intact. Dune never retries by truncating the destination. Use a writable directory on a filesystem that supports atomic replacement. The replacement gets new file metadata and replaces a destination symlink itself. A successful rename provides no guarantee against power loss.

For a binary copy, pass the byte vector directly to `WriteBytes`. This example reads a bundled asset with a 2 MiB limit and replaces a caller-selected file.

```cpp
#include <Dune/Core.hpp>

std::expected<void, dune::Error> ExportIcon(const std::filesystem::path &target) {
  const auto resources = dune::SystemPath(dune::SystemLocation::Resources);
  if (!resources) {
    return std::unexpected(resources.error());
  }
  const auto bytes = dune::ReadBytes(*resources / "Icon.png", 2 * 1024 * 1024);
  if (!bytes) {
    return std::unexpected(bytes.error());
  }
  return dune::WriteBytes(target, *bytes, dune::WriteMode::Atomic);
}
```

See [Files](../../Tests/Files.cpp) for binary round trips, exact limits and failed replacement tests.

## Report the host

`GetSystemInfo()` returns an owned snapshot with `osName`, `osVersion`, `architecture` and `logicalProcessors`. Linux supplies the kernel release. Windows reports the OS build and macOS reports its product version. Missing strings are empty and zero means the hardware concurrency hint is unavailable. This call runs without a display on any thread.

The [system information viewer](../../Examples/Window/SystemInfo.cpp) links Window and optionally Renderer. It prints host details and the window backend. When Renderer is enabled it adds an [offscreen probe](Renderer.md#diagnose-initialization). Run with `--window` on a desktop to inspect live capabilities and, with Renderer, submit one frame.
