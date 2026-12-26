# Third-party notices

Dune's MIT license (see `LICENSE`) covers its own sources, the generated showcase previews and original image and audio test fixtures. In the source tree, see `Examples/Renderer/Showcase/Preview.png`, `Examples/GUI/Showcase/Preview.png`, `Tests/Fixtures/Images.md` and `Tests/Fixtures/Audio.md`. The fixtures are test inputs only and are excluded from installations. This tree bundles no third-party library sources, fonts, recordings or artwork. The macOS and Windows backends use Apple and Microsoft SDKs and system libraries, subject to their respective platform terms. System fonts stay on the host.

| Component | Source and license | Role |
| --- | --- | --- |
| Unicode character properties | Unicode 18.0.0, [Unicode-3.0 notice](#unicode-data) | TextBuffer grapheme and word navigation in Core |
| [GIO and GLib](https://gitlab.gnome.org/GNOME/glib) | LGPL, see the installed GLib license and dependencies | Optional Linux [XDG Desktop Portal](https://flatpak.github.io/xdg-desktop-portal/) file dialogs, desktop services and [GUI accessibility](../Backends/Window.md#gui-accessibility) |
| [GTK 3](https://gitlab.gnome.org/GNOME/gtk) | LGPL, see the installed GTK license and dependencies | Optional Linux [Window prompts and Unix print settings](../Backends/Window.md#native-dialogs) |
| [Xlib](https://gitlab.freedesktop.org/xorg/lib/libx11) | X Consortium, The Open Group, Oracle, Jamey Sharp, Josh Triplett, Red Hat and contributors, MIT/X11 variants in COPYING | X11 backend only |
| [libXrender](https://gitlab.freedesktop.org/xorg/lib/libxrender/-/blob/master/COPYING) | Keith Packard and SuSE, Inc., permissive X11-style notices in COPYING | Optional X11 ARGB cursors and RandR dependency |
| [libXrandr](https://gitlab.freedesktop.org/xorg/lib/libxrandr/-/blob/master/COPYING) | See upstream COPYING and the installed libxrandr copyright file | Optional X11 monitor enumeration and change notifications |
| [libXi](https://gitlab.freedesktop.org/xorg/lib/libxi) | See upstream COPYING and the installed libxi copyright file | Optional X11 touch events |
| [libXfixes](https://gitlab.freedesktop.org/xorg/lib/libxfixes) | See upstream COPYING and the installed libxfixes copyright file | XInput2 dependency |
| [libXext](https://gitlab.freedesktop.org/xorg/lib/libxext/-/blob/master/COPYING) | See upstream COPYING and the installed libxext copyright file | X11 extension dependency of libXrandr |
| [Wayland](https://github.com/wayland-mirror/wayland/blob/main/COPYING) | Kristian Høgsberg, Intel Corporation, Benjamin Franzke, Collabora and contributors, MIT-style license in COPYING | Wayland client |
| [wayland-protocols](https://gitlab.freedesktop.org/wayland/wayland-protocols) | Each XML file carries its own notices. See `CMake/WaylandProtocols.cmake` in the source tree for the selected bindings. | Generated pointer, text, tablet, scaling, viewporter, activation, icon and xdg-shell bindings |
| [libdecor](https://gitlab.freedesktop.org/libdecor/libdecor) | Jonas Ådahl and contributors, [MIT](https://t2linux.com/packages/libdecor) | Wayland decorations, user-supplied system component |
| [libxkbcommon](https://github.com/xkbcommon/libxkbcommon/blob/master/LICENSE) | The Open Group, Daniel Stone, Intel Corporation and contributors, MIT/X11, ISC and historical notices in LICENSE | Wayland key translation |
| [stb_image and stb_image_write](https://github.com/nothings/stb/blob/master/LICENSE) | Sean Barrett and contributors, public domain or MIT | Renderer image import and PNG writing on Windows and Linux |
| [libwebp](https://chromium.googlesource.com/webm/libwebp/+/refs/heads/main/COPYING) | Google Inc., 2010 and contributors, BSD 3-Clause. See also the upstream PATENTS file. | Optional WebP decoding, animation demux and encoding |
| [Pango](https://gitlab.gnome.org/GNOME/pango), [Cairo](https://www.cairographics.org/), [Fontconfig](https://www.freedesktop.org/wiki/Software/fontconfig/), [HarfBuzz](https://github.com/harfbuzz/harfbuzz) and [FreeType](https://freetype.org/) | See each installed package and its transitive dependencies, including the LGPL notices for Pango and GLib | Optional Linux text backend |
| [Vulkan](https://github.com/KhronosGroup/Vulkan-Loader) and [Vulkan-Hpp](https://github.com/KhronosGroup/Vulkan-Hpp) | Khronos and contributors, see installed SDK notices | Optional graphics loader and standalone example headers |
| [shaderc](https://github.com/google/shaderc) | Google and contributors, Apache-2.0 and toolchain dependencies | `glslc` at build time, optional shared runtime shader compiler |
| [libogg](https://github.com/xiph/ogg/blob/master/COPYING), [libvorbis](https://github.com/xiph/vorbis/blob/master/COPYING) and [opusfile](https://github.com/xiph/opusfile/blob/master/COPYING) | Xiph.Org Foundation and contributors, BSD 3-Clause | Optional Ogg import via vorbisfile and opusfile, Vorbis encoding via vorbisenc and libvorbis, and Ogg packaging for both encoders via libogg |
| [Opus](https://github.com/xiph/opus/blob/main/COPYING) | Xiph.Org, Skype, Octasic, Jean-Marc Valin, Timothy B. Terriberry, CSIRO, Gregory Maxwell, Mark Borgerding, Erik de Castro Lopo, Mozilla, Amazon and contributors. See the installed COPYING and patent notices. | Opusfile codec dependency and optional Ogg Opus encoding via libopus |
| [miniaudio](https://github.com/mackron/miniaudio/blob/master/LICENSE) | David Reid and contributors, public domain or MIT No Attribution | Audio decoding, capture, device discovery and playback on Windows and Linux |

The pinned manifest in `vcpkg.json` selects libx11 1.8.14, libxrender 0.9.12#1, libxrandr 1.5.5#1, libxext 1.3.7#1, libxi 1.8.3, libxfixes 6.0.2#1, Wayland 1.25.0, libxkbcommon 1.13.3, stb 2026-08-02 and miniaudio 0.11.26 where those ports build packages. System versions may differ. The permissive licenses allow use alongside Dune. Preserve all applicable original notices for the specific headers, linked libraries, plugins and transitive dependencies in any redistribution. Review the installed triplet's `share/<port>/copyright` files and the operating system packages' copyright files. In particular stb_image and miniaudio compile into enabled builds. The default build omits Audio. In an Audio build, [codec discovery](../../CMake/AudioCodecs.cmake) can enable Ogg encoders independently of decoders. Check the dependencies of each enabled path when preparing notices. The [WAVE](../../Source/Audio/Writer.cpp) and [FLAC](../../Source/Audio/Encode.cpp) writers use Dune’s own implementations.

## Unicode data

Core uses a compact range table derived from Unicode 18.0.0 character properties. The checked-in data comes from ICU 79.1. Dune needs no ICU headers or library to build or run. Include the following notice with redistributed data or associated documentation.

To reproduce the table from the source root, point `ICU_ROOT` at an existing ICU 79.1 installation and run

```sh
mkdir -p Build
c++ -std=c++23 -I"$ICU_ROOT/include" Documentation/Development/Unicode.cpp \
  -L"$ICU_ROOT/lib" -licuuc -o Build/Unicode
Build/Unicode > Build/UnicodeData.hpp
cmp Build/UnicodeData.hpp Source/Core/UnicodeData.hpp
```

For a Unicode update, review the property encodings, Hangul syllable calculation and boundary rules in `Source/Core/TextBuffer.cpp` before updating the generator, version check, table and notice together. Compare forward and backward offsets against the matching ICU character iterator, then rerun the TextBuffer and text layout tests.

```text
UNICODE LICENSE V3

COPYRIGHT AND PERMISSION NOTICE

Copyright © 1991-2026 Unicode, Inc.

NOTICE TO USER: Carefully read the following legal agreement. BY
DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

Permission is hereby granted, free of charge, to any person obtaining a
copy of data files and any associated documentation (the "Data Files") or
software and any associated documentation (the "Software") to deal in the
Data Files or Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, and/or sell
copies of the Data Files or Software, and to permit persons to whom the
Data Files or Software are furnished to do so, provided that either (a)
this copyright and permission notice appear with all copies of the Data
Files or Software, or (b) this copyright and permission notice appear in
associated Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
THIRD PARTY RIGHTS.

IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall
not be used in advertising or otherwise to promote the sale, use or other
dealings in these Data Files or Software without prior written
authorization of the copyright holder.

SPDX-License-Identifier: Unicode-3.0
```
