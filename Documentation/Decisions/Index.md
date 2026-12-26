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

## 025 · Window events and desktop ownership

[Portable keys](../Modules/EventLoop.md) travel with the original native codes. Derive a logical key from the active layout, a physical key from the keyboard position and text from the native text input path. Store the press until release by scan code, including across layout changes. The primary shortcut modifier aliases the platform convention. Event replay needs no display.

The shared FIFO stays on the UI thread. A worker only changes the atomic wake state and interrupts a native timed wait. Arming before the final deadline check avoids losing an early signal. Legacy polls and waits only return events. [Redraw requests](../../Source/Window/Window.cpp) coalesce per ID, with a native pump opportunity on delivery to keep repeated redraws responsive. Controller sampling, key repeat and pending transfers can shorten a wait.

[Transient parents](../../Source/Window/Management.cpp) form an acyclic graph of stable peers. Detach both directions before releasing a native window, especially where native teardown would destroy owned windows. Keep observed state separate from asynchronous commands. Saved placement uses logical client dimensions and a monitor-relative origin. Unsupported positioning stays explicit on Wayland. [Dialogs](../Backends/Window.md#native-dialogs) live in Window and return owned paths. The optional Linux GIO integration uses a private bus connection and context so it can observe a portal reply without dispatching the host application's main loop.

## 026 · Host services and file publication

[Core](../Modules/Core.md) can inspect standard locations and the host without creating directories or connecting to a display. Backend identity belongs to Window. The renderer holds its own initialization diagnostics and optional device fields. Auto retains the failure in diagnostics and releases GPU resources before constructing the Software renderer. Explicit requests remain strict, and successful offscreen probes make no presentation claim.

The [file implementation](../../Source/Core/File.cpp) checks both the size hint and the bytes delivered by the stream. Text preserves bytes after UTF-8 validation. Atomic writes close an exclusive temporary sibling before replacement. Failure never triggers a direct write. This protects the previous directory entry during an ordinary failed save. It does not preserve old file metadata or guarantee recovery after power loss.

## 027 · Bounded data formats

Use one [DataFormats target](../../CMake/DataFormats.cmake) and separate compile-time choices for each codec. The built-in implementations use C++23 with no additional parser packages. An omitted codec retains its API and reports `Unsupported`. A document tree represents typed settings and TOML temporal literals. A separate [table reader](../../Source/DataFormats/Table.cpp) preserves strings and can transfer a row into an application callback without retaining previous records.

A byte cap alone permits large container overhead from many empty fields or tiny values. Pair it with per-document depth and value budgets, and per-table field, record and count budgets. Validate representation on output as well as input. The supported [YAML configuration subset](../Modules/DataFormats.md#yaml-configuration-subset) rejects references, directives and tags. Writers normalize formatting. Test the boundaries in isolation, including the [round-trip fuzzer](../../Tests/FuzzDataFormats.cpp).

## 028 · Markdown reference in the checkout

The [developer guide](../README.md) connects runnable tasks to public declarations. [Reference.py](../Development/Reference.py) uses the Clang syntax tree to select public declarations, source ranges for signatures and adjacent Doxygen comments for contracts. The checked-in [index](../Reference/README.md) includes overloads under one heading and members under their owner. This keeps lookup available without local documentation tools. Regenerate after public header changes and run [reference checks](../Development/Verification.md#markdown-reference).

## 029 · Editing and layout

[TextBuffer](../Modules/TextBuffer.md) keeps the original UTF-8 bytes. An editable position must fall on an extended grapheme boundary. [Generated Unicode properties](../Development/ThirdPartyNotices.md#unicode-data) give Core the same boundaries on each host without a runtime ICU dependency. Word steps use a documented locale-independent convention. A replacement stores the removed and inserted bytes and selection endpoints within the history budget.

[TextInput](../Modules/Window.md#editing-text) owns the current composition preview and translates editing commands on the UI thread. A successful paste makes one edit. The application owns focus, the document and its revision. Renderer needs neither a clipboard nor a live window to shape a document. [TextLayout](../Modules/Renderer.md#editing-geometry) keeps the existing UTF-16 operations and adds UTF-8 offsets with upstream affinity for visual caret movement. The [editor](../../Examples/Renderer/Editor.cpp) caches the layout until its text, wrap width or scale changes.

## 030 · Elapsed time and simulation

[Simulation and timers](../Modules/Core.md#fixed-step-simulation) accept explicit intervals. A caller can replay the same timeline independently of the clock and the rendering loop. The accumulator applies the time scale, clamps elapsed time and bounds the number of steps. It reports discarded time and keeps a fractional step for interpolation. Pause discards incoming intervals. A repeating timer reports the number of elapsed periods without calling user code.

Keep frame statistics separate from pacing. The rolling sample window has a fixed capacity. A percentile query copies the samples so selection cannot change eviction order. [Timing tests](../../Tests/Timing.cpp) require no wall clock or sleeping.

## 031 · Client hit tests and pointer motion

The stable peer owns the [hit test](../Modules/Window.md#custom-window-hit-testing) so a native press can start an interactive move or resize synchronously. Logical coordinates keep the callback independent of the screen scale. Fixed-size windows ignore resize results. Missing callbacks, recursion and exceptions fall back to ordinary input. The [desktop backend](../Backends/Window.md#custom-window-hit-testing) retains control of its native decorations. AppKit checks the client region at window dispatch before the system can consume a corner press. On Wayland a deferred event-loop response could lose the serial required by the compositor.

[Cursor style](../Backends/Window.md#extended-cursor-styles), hit testing and pointer constraints are independent. Relative motion can dissociate the mouse on AppKit. Confinement keeps the system pointer associated and uses absolute event positions. Only an out-of-bounds pointer needs a correction. Compute deltas between bounded positions and rebase on a correction or geometry change. The [desktop tests](../../Tests/Desktop.cpp) cover scale, overshoot, reversal, edge anchoring and size constraints.

## 032 · Capture timing and recovery

Core's [CaptureStamp](../Reference/Core/Time.md#capturestamp) identifies one camera frame or the first frame of an audio block. Convert native times to the monotonic clock when possible and mark arrival estimates. Frame sequence numbers reflect known losses within one stream. Signal discontinuities so a client can forget stale matches. Only the [synchronization example](../../Examples/Media/Sync.cpp) needs both capture modules.

The [audio queue](../../Source/Audio/CaptureQueue.hpp) preallocates samples and block descriptors. A single callback publishes what fits and counts the remaining frames as overruns. A partial read copies the descriptor before returning space, then advances the first frame time and sequence on the next read. File access and recovery stay on control threads.

[Device monitors](../Modules/Devices.md) compare successful snapshots on demand. This keeps detection independent of the UI event loop. Applications choose the polling interval and may miss transient changes. Explicit audio choices and open cameras retain the selected identifier for recovery. Only default audio selection resolves a fresh default on reopen. A replacement must start successfully before the previous stream is released, so exclusive drivers may require a separate close and open.

## 033 · Bounded audio export

The [WAVE writer](../../Source/Audio/WaveWriter.hpp) checks frame alignment, sample validity and the final padded RIFF extent before appending. Conversion uses fixed scratch storage. Callers must [finalize](../Modules/AudioWriter.md#stream-a-wave-file) to report seek, header and close failures. Direct writes allow recordings much longer than the in-memory queue, but a failed save can leave an incomplete destination.

[Encoder discovery](../../CMake/AudioCodecs.cmake) is independent of import. WAVE and 16-bit stereo FLAC work without new packages. The [FLAC writer](../../Source/Audio/Encode.cpp) uses constant and verbatim subframes, trading compression on varying signals for bounded memory and a small implementation. The [Ogg writer](../../Source/Audio/OggWriter.cpp) uses optional encoder and container packages.

## 034 · Camera configuration and CPU images

[Camera modes](../Modules/Camera.md#choose-a-mode) describe the native stream. A driver can substitute a format while opening, so verify the negotiated mode for an exact request. Queue depth remains a preference. Read [controls](../Modules/Camera.md#camera-controls) from the selected device and query again after changing automatic mode. A camera sample always owns its converted image independently of the capture buffers.

Implement [image processing](../Modules/Renderer.md#cpu-image-processing) on CPU pixels so the same edits work in headless tools and live previews. Preserve the source. Check output dimensions and kernel sizes before allocating. Interpolate premultiplied linear-light samples to avoid leaking colors through transparent edges. Convolution keeps the center opacity. [Reference tests](../../Tests/ImageProcessing.cpp) cover the edges and exact byte-preserving transforms.

## 035 · Modal Window dialogs

[Window dialogs](../Modules/Window.md#native-dialogs) borrow one live owner. The [shared scope](../../Source/Window/Dialogs.hpp) rejects nested dialogs on the UI thread, including from progress callbacks. [Validation](../../Source/Window/Prompts.cpp) bounds text, button arrays and action IDs before constructing native controls. Adapters return positions in the original button list. Only the shared code maps a position or dismissal to an application ID. An absent decision must never destroy unsaved work. The [example](../../Examples/Window/Document.hpp) keeps the document until explicit discard or a completed write.

Modal progress polls a nonblocking application callback on a native timer. This keeps native state on the window thread and lets the application manage synchronization, work lifetime and cancellation. The callback never needs a window handle. Masked input starts empty and returns ordinary text only on acceptance. Printer selection captures portable settings, leaving rendering and job submission outside Window.

[Desktop adapters](../Backends/Window.md#native-dialogs) use AppKit, Win32 or the optional system GTK 3 SDK. Linux file selection keeps using the portal. GTK's separate display connection requires pumping Dune traffic and running the default GLib context during presentation. A compositor may deny parenting or focus. Expose missing services through `Unsupported` and keep optional Dune modules out of the dependency graph.

## 036 · Desktop commands and services

[Command lists](../Modules/Commands.md) own action state separately from menu structure. Resolve IDs at activation, so shortcut, native selection and programmatic invocation have the same scope and enabled checks. Keep bars and popups on [stable peers](../../Source/Window/Peer.hpp). Native targets queue values and never call application handlers. Cancel popup tracking before teardown. A desktop without a compatible menu host can still resolve shortcuts. [Tray icons](../Modules/Tray.md) reference application actions and leave the last-window rule intact.

[Appearance monitoring](../Modules/Services.md) starts on demand. The pump samples changes and drains service replies on the window thread, respecting earlier application deadlines. A missing setting, an unavailable service and a denied submission carry different results. Permission requests are explicit. Validate [browser URLs](../Modules/Commands.md#open-documentation) before handing them directly to native launch services.

[Clipboard representations](../Modules/Clipboard.md) use owned values and Core colors to keep Window independent of Renderer. Bound transfers, decoded pixels and path counts before conversion. Reuse the display connection's delayed selection and cancellation rules on Linux. Application-level change events are hints to discover the current formats again.

## 037 · Immediate-mode GUI and overlays

[GUI](../Modules/GUI.md) links Window and transitively Core. The application submits its visible controls to one main-thread context per window. It owns values, documents, graphs, scroll positions and panel layout. The context keeps a flat list of clipped targets for event routing, plus focus, capture, composition, transitions and in-progress gestures. It validates targets again during submission. An omitted control cannot receive the next action. Window identifies [indirect contacts](../Reference/Window/Event.md#eventtouch) at the source. GUI leaves them for application gestures so a trackpad finger cannot take capture away from the mouse. Replay follows the same rule. Native bridges expose a frame snapshot and return queued actions by ID. They never hold pointers to application values.

[Layout](../../Source/GUI/Layout.cpp) and hit testing use logical bounds. [Control painting](../../Source/GUI/Widgets.cpp) aligns the outer edges to the same pixel centers as the renderer’s clip and derives both inner edges from one stroke width. Focus rings fit inside those bounds. Tabs and lists keep contiguous hit targets while their selected fills leave a gutter. A tab strip resolves the active index before painting so an arrow key can select an earlier sibling in the same submission.

[Buttons](../../Source/GUI/Buttons.cpp) share theme colors, caption placement and focus painting. A split button or group reserves one layout slot. Each part gets a distinct hit rectangle and accessible name. Adjacent cells clip one rounded perimeter to shared edges. A segmented control exposes radio choices with one Tab stop, while independent actions retain individual Tab stops. The [split button](../../Source/GUI/Navigation.cpp) uses the dropdown popup and returns the main action separately from a menu choice. The application owns the selected value and dispatches any action.

When both modules are enabled, [Renderer::DrawGUI](../../Source/Renderer/GUI.cpp) consumes the completed context’s draw span and scale or an explicit [GUIFrame](../../Include/Dune/GUI/Frame.hpp). Beginning or cancelling a submission invalidates the context’s drawing view. Renderer needs no calls into the GUI library. Clients link the two components independently. The renderer owns the image bindings and bounded layout cache, so both follow its identity across moves. It rejects foreign textures at bind time.

The [window peer](../../Source/Window/Peer.hpp) holds a weak reference to its presenter’s text engine. A live GUI submission borrows an explicit engine if supplied, otherwise it retains the presenter’s engine through completion or cancellation. This lets layout use the same metrics as drawing from the first frame without a global registry. The text engine translates between UTF-8 byte offsets, logical positions and shaped pixel geometry. A renderer-free replay uses grapheme cells. Clipped selection fragments share one frame-owned text run. Oversized text layouts bypass the persistent cache. Each overlay suspends the current renderer stacks and resource bindings, preserves order and restores state even after a drawing failure. The [pixel tests](../../Tests/DrawGUI.cpp) exercise scale and resource identity.

[Panel layouts](../../Source/GUI/Workspace.cpp) use stable application keys. Validate a bounded, versioned snapshot in fixed storage before allocating the restored layout. This keeps DataFormats optional. A drag emits at most one typed transfer on release. The [node editor](../../Source/GUI/Nodes.cpp) reports proposed edits, leaving graph validation, undo and persistence to the application. See [verification](../Development/Verification.md#immediate-mode-gui).
