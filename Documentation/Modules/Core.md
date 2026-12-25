# Core services

Link `Dune::Core` and include `<Dune/Core.hpp>` or the individual headers. Core has no global initialization or shutdown sequence and no display or audio dependencies. [Values and animation](Values.md) covers vectors, geometry, transforms, colors, interpolation and timelines.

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
