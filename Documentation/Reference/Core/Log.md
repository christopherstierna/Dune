# Log · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Animation/Keyframes example](../../../Examples/Animation/Keyframes.cpp)

Link `Dune::Core` and include [`<Dune/Core/Log.hpp>`](../../../Include/Dune/Core/Log.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Severity

```cpp
enum class Severity
```

Diagnostic priorities in increasing order.

| Enumerator | Contract |
| --- | --- |
| `Debug` | Detailed execution traces. |
| `Info` | Routine status. |
| `Warning` | Recoverable abnormal condition. |
| `Error` | Failed operation. |
| `Off` | Disable output. |

## Logger

```cpp
class Logger
```

Thread-safe, independently configured logger. Callbacks run synchronously on the calling thread and may run concurrently or replace themselves. No real-time guarantees.

| Member | Contract |
| --- | --- |
| `using Callback = std::function<void(Severity, std::string_view)>` | The view is borrowed only for the duration of the call. |
| `explicit Logger(Severity threshold = Severity::Info)` | Start with stderr output, filtering Debug by default. |
| `void SetLevel(Severity threshold) noexcept` | Set the minimum accepted severity. |
| `void SetCallback(Callback callback)` | Replace the sink. Empty disables output. In-flight calls retain their current sink. |
| `void Write(Severity level, std::string_view message) const` | Forward a message to the active sink. Propagates user callback exceptions. |
