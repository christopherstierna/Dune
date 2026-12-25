# Contributing to Dune

Read the [source map](Documentation/Architecture/Overview.md) and the affected [module guide](README.md#choose-a-module) before editing. For [planned features](Documentation/Development/Roadmap.md#planned-releases), follow the linked handoff and [record progress](Documentation/Development/FeatureHandoff.md#recording-progress) under the original item number. Track [native verification](Documentation/Development/Roadmap.md#native-evidence) separately from implementation status. Keep each change buildable and reviewable.

1. State the observable contract, including invalid input, thread, lifetime and capability behavior. Identify affected consumers and add a focused regression test.
2. Keep the public declaration under `Include/Dune` with Doxygen comments and only necessary includes. Use a generated export macro for public out-of-line symbols. Keep native details in `Source`. Follow `.clang-format` and the conventions in the architecture overview.
3. Keep optional dependencies private, declare the manifest feature, pin the registry, prefer exported CMake targets and review [third-party notices](Documentation/Development/ThirdPartyNotices.md) before adding packages. Preserve default-off features and the embedding project's toolchain. Never download dependencies at configure time.
4. Update the [Markdown documentation](#markdown-documentation) in the same change. Keep examples, architecture guides, capability tables, [decisions](Documentation/Decisions/Index.md), [changelog](Documentation/Development/CHANGELOG.md) and verification status current. Document a migration for any breaking change.
5. Follow the [verification guide](Documentation/Development/Verification.md). Exercise the affected preset and a build with the feature disabled. Check shared symbol visibility, installed client, independent headers, examples, formatting and static analysis. For high-frequency work record before/after benchmarks. For import changes include bounded malformed inputs and fuzz coverage.
6. State the compiler, platform, configurations, commands, results, remaining risks and unverified behavior. Keep generated files under Build. Do not set up hosted workflows, release jobs or publishing.

## Markdown documentation

Every change includes updates to the affected Markdown pages. For a public API, behavior, default, build option or platform change, explain what application developers need to do in the [user guides](README.md#choose-a-module) and update the relevant Markdown API reference. Create missing coverage as you go. Keep Doxygen comments and usage examples in sync. For internal work, update the relevant architecture, development or verification notes.

Link new pages from the relevant guide or index. Check relative links and headings, verify signatures against the public headers and build changed runnable examples with the documented options. Include the documentation links and verification results when [recording progress](Documentation/Development/FeatureHandoff.md#recording-progress).

## Common changes

* For a window event or platform backend, preserve the routing and teardown rules in [Window](Documentation/Modules/Window.md). Extend capability tests and add an integration example that surfaces failures.
* For a drawing primitive or image format, update both validation and implementation. Compare reference pixels and revise the [renderer matrix](Documentation/Backends/Renderer.md). Keep direct native interop usable without Renderer.
* For an effect, follow the preparation and processing split in [Audio](Documentation/Modules/Audio.md). Validate parameters before allocating. Test the impulse response, bypass, wet blend, tails and reset.
* For an algorithm in [Math](Documentation/Modules/Math.md), specify precision, domain and coordinate conventions. Exercise round trips, boundaries and degenerate inputs. Move a value to Core only if it belongs in the shared foundation.
