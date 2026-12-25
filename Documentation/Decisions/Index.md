# Architecture decisions

## 001 · Separate module targets

**Problem.** Window users need vectors and colors with all optional features off. Rendering, device access and linear algebra have different runtime and package requirements.

**Decision.** Place fixed-size values, affine transforms and stateless animation math in Core. Math adds matrix and geometry algorithms as a header-only target. Audio needs Core alone. Renderer links Window for presentation and stays lazy about display access. CMake usage requirements select optional umbrella includes. SDK-only configurations avoid third-party codecs.

**Alternatives and consequences.** A monolithic library would simplify linkage but bring framework dependencies into unrelated builds. Moving every numeric helper into Math would couple the base window interface to an optional target. The chosen design keeps the public scalar and vector types identical in all builds. Renderer still links the platform library for offscreen use. A future graphics abstraction can sit below it.

## 002 · Native peers and shared events

**Problem.** Native event callbacks need stable addresses even when the owner moves. UI threading and capabilities differ between systems.

**Decision.** A move-only Window owns one heap-resident peer. Compile one native backend per build. Use a single application-thread event queue, stable numeric IDs and value payloads. Register for AppKit notifications, dispatch Win32 messages, share an Xlib connection or use libdecor with Wayland. The application explicitly accepts close requests by releasing the owner.

**Alternatives and consequences.** Per-window pumps risk consuming each other's messages. An event thread conflicts with AppKit's main-thread model. A runtime Linux backend switch would add both dependency sets. Separate builds keep dependencies narrow at the cost of runtime selection. Borrowed native handles allow external graphics without transferring ownership. Wayland placement, focus and mapping restrictions remain explicit.

## 003 · Failure and resource contracts

**Problem.** Construction must yield a usable owner. Routine failures such as missing files, unsupported capabilities and hardware removal need actionable diagnostics.

**Decision.** Constructor and invariant failures use exceptions. Recoverable operations return `std::expected<T, Error>`. Absent events and mathematically undefined outputs use empty values when a diagnostic would add little. Resource references are either borrowed with explicit invalidation rules or retained through a shared representation. Renderer identity survives moves and protects against cross-renderer use. Audio buffers retain immutable PCM across independent cursors.

**Alternatives and consequences.** Universal status codes would permit partially initialized owners. Exceptions for every failed import would burden normal fallback. Reference counting every object would obscure deterministic native destruction. Callers must still respect the lifetime of a window borrowed by a presenter and a sound reference borrowed from a bus.

## 004 · Shared drawing semantics and separate audio production

**Problem.** Reproducible tests must run without a display or audio endpoint. GPU readback and native device callbacks have very different costs.

**Decision.** Rendering validates a shared draw command, then evaluates clipped bounds in a CPU loop or Metal compute kernel. Resource upload, readback and frame boundaries are explicit. Audio production and DSP run on an application-controlled thread. Hardware callbacks drain a bounded single-producer/single-consumer queue. File work stays on the producer side.

**Alternatives and consequences.** A thin wrapper over unrelated native shape APIs would make coverage tests backend-dependent. A GPU-only design would preclude CPU image tests. Mixing from a mutable live graph in the device callback would require additional synchronization. The design accepts one Metal dispatch per primitive and explicit audio queue pacing. Keep the [renderer](../Modules/Renderer.md) and [audio](../Modules/Audio.md) contracts and test evidence current when changing either.

## 005 · Audio container checks before decoding

**Problem.** System decoders may accept a truncated RIFF data chunk or allocate storage from a malformed FLAC tag count before Dune receives format information.

**Decision.** Share bounded container checks across the audio backends and all input paths. Validate lengths against the available bytes, cap metadata and check simple PCM frame sizes before creating the decoder. File checks skip sample payloads using random access. Use the backend for tag interpretation and sample decoding. Check actual output against the [frame budget](../Modules/Audio.md#decoder-limits) even when a codec cannot report an exact length.

**Alternatives and consequences.** Trusting codec output alone missed both regressions. A complete format parser would duplicate codec work. The bounded checks add reads at open time and restrict WAVE to one format and one data chunk. They cannot detect all compressed stream corruption. Keep [fixtures](../../Tests/Fixtures/Audio.md) shared between routine tests and fuzz runs.

## 006 · Shared stroke coverage and clipping

**Problem.** Overlapping translucent line segments darken joins. Splitting a stroke into separately blended triangles also risks seams at antialiased edges.

**Decision.** Expand a [styled stroke](../../Source/Renderer/Stroke.cpp) into convex pieces and circular sectors in renderer-owned scratch. Group consecutive segments in a binary bounding hierarchy. Each sample traverses this shared representation and exits on the first covered piece. Include a sample only if it passes every active framebuffer-space clip. The software and Metal implementations blend once per pixel. Existing line APIs keep their separate draws.

**Alternatives and consequences.** A coverage texture would need extra target-sized storage and synchronization. The hierarchy adds linear preparation work and lets both rasterizers skip distant pieces. Dense overlapping paths can still require a scan of all pieces per sample. Metal copies geometry larger than 4 KiB to a buffer retained through completion. Contour budgets keep clip storage and per-sample work bounded.

## 007 · Texture sampling and mipmap lifetime

**Problem.** Atlas sampling must avoid neighboring frames. Minification needs a stable filtered representation of the current pixels on both renderers.

**Decision.** Address each tap inside the selected frame. Generate mipmaps explicitly on the shared base resource, then select levels once per affine draw. The [same CPU reduction](../../Source/Renderer/Software.cpp) handles odd dimensions and transparent edges on both backends. Publish only a complete chain. Invalidate it on successful updates and when beginning a frame on that target. Restrict trilinear filtering to whole textures because downsizing an atlas can combine texels across frame boundaries.

**Alternatives and consequences.** Native GPU generation could avoid readback but would require separate checks for alpha and edge weighting. Building the chain on first use could stall an active frame. The explicit [sampling contract](../Modules/Renderer.md#texture-sampling) keeps this work between frames and lets callers opt out of extra storage. A square power-of-two chain uses about one third more pixel storage. Thin one-dimensional chains can approach twice the base storage.

## 008 · Blend coverage and destination masks

**Problem.** A color under zero alpha can tint a translucent foreground if blend functions operate on the full pixel. Multiplying source opacity by coverage before applying an inward mask can also erase samples outside the shape.

**Decision.** Apply color functions only to the region where source and destination overlap. Combine that contribution with the uncovered source and destination in premultiplied encoded sRGB. For inward and outward masks, interpolate between unchanged and masked destination alpha by shape coverage. [Software](../../Source/Renderer/Software.cpp) and [Metal](../../Source/Renderer/Metal.mm) store the same straight-alpha bytes at draw boundaries.

**Consequences.** A mask only affects its footprint. The existing `Replace` edge rule remains intact. [Reference pixels](../../Tests/Renderer.cpp) cover transparent RGB, saturation, clipped sprites, alpha rounding and partial coverage. A linear-light target would need a separate color-space contract.

## 009 · Controller state and event delivery

**Problem.** The application thread owns the event queue. A blocking wait for native window messages alone can miss controller changes indefinitely.

**Decision.** Poll the native sources on the window thread and bound native waits when polling is enabled. Convert each sample to a common [profile](../../Include/Dune/Window/Gamepad.hpp) and [emit changes](../../Source/Window/GamepadEvents.hpp) by connection ID. Probe missing slots less often. Release controller records when the final window closes. On Windows only the motor stop runs on a timer thread, with outstanding callbacks drained before reuse or teardown.

**Consequences.** Controller activity wakes an otherwise idle event loop. Pure snapshots can miss short taps, while the Linux joystick reader preserves transitions in a batch. New devices may take a discovery interval to appear. No worker thread dispatches window events.

## 010 · Native transfer lifetimes

**Problem.** Clipboard ownership can outlive an individual window. A drop can arrive in pieces and the destination can disappear before the final byte. A blocked receiver must not stall normal event dispatch indefinitely.

**Decision.** Own the [X11 selection](../../Source/Window/X11Transfer.hpp) or [Wayland device](../../Source/Window/WaylandTransfer.hpp) on the shared display connection. Keep immutable data for outstanding sends. Associate one incoming drop with its live peer and cancel it on teardown. Check the byte budget before each append. Decode local URIs after complete receipt with one [bounded parser](../../Source/Window/Transfer.hpp). Queue only owned values. Keep the existing synchronous clipboard query with a bounded wait for the other client.

**Consequences.** Applications must keep pumping events while offering text. Linux selection ownership can end at final window teardown. The clipboard query can delay the calling thread, and Wayland dispatch may queue unrelated events while it waits. Background dispatch would complicate native ownership and cancellation. [Limits and capabilities](../Backends/Window.md#linux-clipboard-and-drops) remain explicit.

## 011 · Order-preserving Metal batches

**Problem.** Thousands of independent sprites can spend more time issuing dispatches than shading pixels. Reordering by texture changes the result of overlapping blends.

**Decision.** Use the third dimension of a compute dispatch for consecutive draws that have equal clipped sizes, identical texture bindings and pairwise disjoint pixel rectangles. [Metal](../../Source/Renderer/Metal.mm) copies at most 21 command records into a 4 KiB inline argument and holds strong references to both sampled levels. Flush before borrowing geometry or path data, on incompatible draws, on an explicit boundary and at frame end.

**Consequences.** A bounded linear scan protects against races without sorting or per-frame allocation of batch storage. Rotated geometry can block grouping even when its visible pixels are disjoint. The immediate [software reference](../../Source/Renderer/Software.cpp) and [forced single draws](../../Tests/Batching.cpp) remain available for comparisons.

## 012 · Stream ownership and refill timing

**Problem.** File I/O and decoder seeks have unpredictable latency. Decoding in a mixer callback risks stalls. Decoding entire tracks defeats the memory benefit of streaming.

**Decision.** Each [streamed sound](../../Source/Audio/Mixer.cpp) owns its decoder and a bounded ring of source frames. The mixer thread calls `Refill` between render blocks. Rendering only consumes available samples and common DSP state. Loop seams include interpolation lookahead. Seeking invalidates pending input.

**Consequences.** Applications schedule refills according to the source rate, playback speed and block size. Starved voices pause advancement and contribute silence until refilled. Other sounds can proceed. A dedicated producer would require synchronization and cancellation during seeks and teardown.

## 013 · Initial opacity and Windows device contexts

**Problem.** A private Win32 device context for external OpenGL is incompatible with layered window opacity. Changing the native window after creation would invalidate borrowed handles.

**Decision.** Keep the existing default class. An explicit [initial alpha](../../Include/Dune/Window.hpp) selects a separate layered class at creation, including for fully opaque windows. Apply the value before showing a supporting window. Unsupported explicit requests fail construction.

**Consequences.** Existing Windows clients keep their private device context. Clients that need later opacity changes must opt in up front. Other backends keep their previous runtime capability rules.

## 014 · Text layout and rasterization

**Problem.** Paragraph placement, hit testing and bitmap padding must share one coordinate system across different native layout engines.

**Decision.** Measure with CoreText or DirectWrite, then use a [shared frame calculation](../../Source/Renderer/Text.cpp) to bound storage and place content. Native engines own shaped text and expose primary font metrics. DirectWrite renders to a CPU WIC bitmap, avoiding a GPU or desktop requirement.

**Consequences.** Installed fonts and fallback affect line breaks. Decision 018 extends these backends to private font data, Windows glyph runs and Linux shaping. Each layout stays on its owning thread.

## 015 · Temporary display ownership and Linux input

A desktop mode change is session-wide. One stable peer holds the original setting, checks focus before entry and attempts to restore on release or destruction. Ordinary fullscreen remains independent. Wayland delegates modes to the compositor. X11 avoids reconfiguring unrelated outputs.

Independent optional protocol groups preserve compatibility with older Wayland installations. Input transactions are per seat, pen samples per tool and scaling per surface. X11 uses native XIM deltas. Only committed text enters documents. Optional evdev vibration uses the matching sysfs device, independent of input discovery.

## 016 · Mixed GPU batches and color storage

[Batch.cpp](../../Source/Renderer/Batch.cpp) generalizes decision 011. Keep one 192-byte command layout across processors. Group consecutive, disjoint destination bounds in a three-dimensional grid with a bounded padding ratio. Compare resource identities, retain borrowed resources and copy geometry before returning. Binding changes flush. Overlap always starts a new group so no atomics are needed for compositing. The CPU reference executes the same operations in order.

Keep one storage format per renderer and convert at resource boundaries. This makes uploads, updates and render targets compatible within the instance. Linear or associated RGBA8 trades precision for predictable storage. Coverage resolves independently of source shading, so a four-sample Metal mask does not multiply texture or paint work. [Reference tests](../../Tests/Renderer.cpp) cover format round trips, masks, invalid shaders and pixel coordinates.

## 017 · Vulkan and Windows presentation

Use Vulkan compute on Linux to preserve order, stencil-free path coverage and packed pixel readback on X11 and Wayland. The Windows path shares [one HLSL implementation](../../Source/Renderer/Raster.hlsl) through D3D11. Direct2D presents the converted surface, leaving native paragraph rasterization independent of a hardware device. Software remains the explicit default. Hardware selection never silently switches APIs.

Vulkan retains the device with resources but keeps native surfaces with the renderer. Bound the outstanding work with two fenced submission slots. Preserve strong resource references across submission and wait before mapped CPU updates. The trade-off is potentially slower access to host-visible memory on discrete devices. Measure against dedicated device storage before adding staging transfers. [OpenGL](../../Examples/Interoperability/Graphics/OpenGL.cpp) remains available for external graphics. Confirm production driver behavior on each Linux protocol before claiming parity.

## 018 · Native shaping and a bounded glyph page

Keep font ownership local to a paragraph. A [shared directory check](../../Source/Renderer/Text.cpp) validates collection indices and table bounds before passing the bytes to the native engine. CoreText descriptors, an isolated DirectWrite loader and a private Pango Fontconfig map avoid process-global font registration. Pango converts UTF-8 indices to the same UTF-16 offsets the other backends expose.

A [glyph page](../../Source/Renderer/GlyphAtlas.cpp) stores coverage with a one-pixel gutter. Its cache uses weak layout ownership, face and glyph identity. This avoids conflating fallback or variable faces with the same glyph numbers, and avoids retaining entire source fonts. The fixed page and entry budget bound storage. Complete paragraph rasterization remains available for effects and color. The [text guide](../Modules/Renderer.md#variations-effects-and-atlases) shows both paths.

## 019 · Bounded imports and independent codec packages

Discover WebP, Vorbis and Opus independently in their owning modules. Retain the package discovery route for static clients. Check imported targets before loading a component so that incomplete codec packages affect only the modules using them. Do not initialize a device to decode a file. [WebP](../../Source/Renderer/WebP.cpp) decodes to straight RGBA and checks the canvas before allocating a composited frame. Codec-internal scratch memory is additional to the advertised limits.

[Ogg](../../Source/Audio/Ogg.cpp) checks framing and metadata before opening a borrowed memory span or a seekable disk source. Resolving every page length up front makes opening long files more expensive. It bounds header and packet sizes and excludes chained streams with different formats. Established libraries perform decompression. The [pulse tests](../../Tests/Fixtures/Audio.md) caught missing initial Vorbis packets in AudioToolbox and stale samples after short forward seeks in opusfile 0.12. Use vorbisfile for Vorbis, and clear the previous packet on Opus seeks. The Apple Opus fallback passed the same sample checks.

## 020 · Optional decoder workers, speaker layouts and filtered voices

Keep the stereo mixer and linear voice defaults. [Channel labels](../../Include/Dune/Audio/Channels.hpp) let callers inspect original PCM or request the same weighted stereo mix as the decoder. Device queues accept complete interleaved frames. A [replacement endpoint](../../Source/Audio/Output.cpp) is opened before the old one closes to preserve working playback if selection fails.

[Background decoding](../../Source/Audio/DecoderWorker.cpp) extends decision 012 with one worker and a second block per opted-in voice. The control thread polls and copies published samples between blocks. Generation changes cancel stale reads. The worker never writes the render queue. Stopping joins before the decoder is released. This trades an additional copy and bounded memory for simple single-owner graph state. The [mixer](../../Source/Audio/Mixer.cpp) tracks whole source frames and fractional progress separately. At normal speed one source frame spans as many ticks as the output sample rate, and each output frame advances by the source sample rate. This keeps loop boundaries and completion exact for integer sample rates.

The [windowed-sinc filter](../../Source/Audio/Resampling.hpp) prepares coefficients outside rendering and retains 15 history samples. Endpoint holds and a finite kernel keep access bounded across loops and seeks.

## 021 · Wayland icons and focus requests

Generate the [Wayland protocol bindings](../../CMake/WaylandProtocols.cmake) independently when their XML files are installed. For icons the generated code also needs xdg-shell declarations. Keep libdecor in charge of the surface role. Send immutable square buffers and reset with a null icon. This preserves the same rectangular RGBA input contract as the other peers.

The focused Dune peer supplies the input serial for a single activation request. The connection owns the pending token and cancels it if the source loses focus or either peer closes. This prevents a delayed reply from using a dead surface. An activation can change focus, so the attention action continues to return `Unsupported`. See the [Wayland guide](../Backends/Wayland.md#input-and-controls).

## 022 · Numeric range in geometry

Scale the two triangle coordinates independently by powers of two before computing area ratios. This preserves barycentric weights and avoids overflow or underflow for many extreme scales. [Oriented box overlap](../../Include/Dune/Math/Bounds.hpp) tests the two sets of face normals and the cross products of edge directions. Comparing only the faces can miss a gap between skew edges. The caller chooses a tolerance in world units. The zero default matches the closed-box convention. [Tests](../../Tests/Math.cpp) include the skew-edge case and randomized transforms.

## 023 · Camera frames and installed fonts

Both features belong to Renderer because `Image` and `TextStyle` already live there. Moving them into Window would pull image and typography backends into every application. Neither feature needs an active drawing context, a GPU or the Audio module.

[Camera](../../Include/Dune/Renderer/Camera.hpp) owns a single video stream. Drivers can reclaim a sample immediately after the next read, buffer return or disconnect. Dune validates and copies the sample into a top-down RGBA image before releasing it. This costs a frame copy and gives callers ordinary pixels they can edit, save and upload after capture stops. Device acquisition is explicit. On Linux an explicit ID opens only the selected V4L2 device. Callers choose a bounded wait or poll for new frames and reopen after loss.

[System fonts](../Modules/Renderer.md#system-fonts-and-font-picking) are snapshots of family and style names. File paths and native handles would tie callers to a particular font store or loader. Snapshots can go stale, so an explicit face must resolve when laying out text. A family alone retains the normal substitution behavior. Native dialogs require a live window on its UI thread. On Linux, Pango supplies the list and the application supplies the controls, keeping the choice of GUI toolkit with the application.

## 024 · Renderer selection and discovery

Keep Software as the default for both constructors so existing CPU work stays independent of hardware. Only [Auto](../Modules/Renderer.md#choosing-a-backend) permits a retry. Validate the public arguments first, then construct the platform renderer for the actual target. On a backend initialization failure, release the entire attempt before reporting the reason and starting a fresh software renderer. This preserves window ownership and a single concrete renderer identity. A later device loss still requires explicit recovery.

[Discovery](../../Source/Renderer/Renderer.cpp) checks GPU initialization with a small offscreen target. This costs a device setup per probe and avoids requiring a window or keeping a global device cache. A window may impose additional swapchain and queue requirements. Automatic construction skips the discovery pass to avoid duplicate work. [Selection tests](../../Tests/BackendSelection.cpp) exercise failure paths without hardware.
