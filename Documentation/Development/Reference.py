"""Refresh the checked-in reference from Clang's public declaration ranges.

From the project root, configure the all preset and run this file with Python 3.
Use --check to compare without writing. Readers need neither Clang nor Python.
"""
import argparse
from collections import defaultdict
import html
import json
from pathlib import Path
import re
import subprocess

reference = Path("Documentation/Reference")
include = Path("Include/Dune")
modules = {
    "Core": ("Animation/Keyframes", "Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display."),
    "Window": ("Window/BasicWindow", "Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`."),
    "GUI": ("GUI/Replay", "Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display."),
    "Math": ("Math/Projection", "These templates use Core values. Angles are radians, vectors are columns and matrices use row-major storage. Check optional results before using degenerate geometry."),
    "Renderer": ("Renderer/Window", "Keep each renderer and its resources together. Window presentation runs on the main thread. Offscreen software drawing needs no display. Frame coordinates use physical pixels."),
    "Audio": ("Audio/OfflineMix", "Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback."),
    "DataFormats": ("DataFormats/Settings", "Input is borrowed for the call. Returned documents, rows and strings own their contents. An omitted codec returns `ErrorCode::Unsupported`. File operations use Core and need no window."),
}
examples = {
    "GUI/GUI": "GUI/Settings", "GUI/Nodes": "GUI/Showcase", "GUI/Workspace": "GUI/Showcase",
    "GUI/Accessibility": "GUI/Showcase", "GUI/Style": "GUI/Showcase", "GUI/Layout": "GUI/Settings",
    "Core/File": "Core/Settings", "Core/System": "Window/SystemInfo", "Core/Error": "Core/Settings",
    "Core/Time": "Core/Simulation", "Core/Color": "Renderer/Window", "Core/Transform": "Renderer/Window",
    "Core/TextBuffer": "Core/Editing", "Window/TextInput": "Renderer/Editor",
    "Core/Flags": "Input/Shortcuts", "Core/Vector": "Math/Projection", "Core/Geometry": "Renderer/TextureSampling",
    "Window/Window": "Window/MultipleWindows", "Window/Dialog": "Window/Dialogs",
    "Window/Gamepad": "Input/Gamepad", "Window/Keyboard": "Input/Shortcuts",
    "Window/Commands": "Window/Commands", "Window/Clipboard": "Window/Clipboard",
    "Window/Services": "Window/Services", "Window/Tray": "Window/Tray",
    "Window/Native": "Interoperability/Graphics/OpenGL",
    "Renderer/Camera": "Renderer/Camera", "Renderer/Devices": "Renderer/CameraDevices", "Renderer/Image": "Renderer/Photo",
    "Audio/Input": "Audio/Recorder", "Audio/Writer": "Audio/Export",
    "Renderer/Text": "Renderer/Font", "Audio/Output": "Audio/StreamPlayback",
    "Audio/Import": "Audio/StreamPlayback", "Audio/Channels": "Audio/StreamPlayback",
}
extra = {
    "GUIContext": "See the [frame loop](../../Modules/GUI.md#frame-loop), [controls](../../Modules/GUI.md#controls-and-layout), [buttons](../../Modules/GUI.md#buttons) and [input routing](../../Modules/GUI.md#input-and-accessibility).",
    "GUIWorkspace": "See [saving a workspace](../../Modules/GUI.md#docking-and-persistence) and [workspace tests](../../../Tests/GUIWorkspace.cpp).",
    "GUIGraphEdit": "See the [node canvas](../../Modules/GUI.md#node-editor) and [application model](../../../Examples/GUI/Showcase/Graph.hpp).",
    "CaptureStamp": "See [matching camera frames to audio blocks](../../Modules/Devices.md#match-a-video-frame-to-audio) and [the synchronization demo](../../../Examples/Media/Sync.cpp).",
    "Camera": "See [mode selection](../../Modules/Camera.md#choose-a-mode), [controls](../../Modules/Camera.md#camera-controls) and [live filters](../../../Examples/Renderer/Webcam.cpp).",
    "CameraDeviceMonitor": "See [device discovery](../../Modules/Devices.md) and [the camera inspector](../../../Examples/Renderer/CameraDevices.cpp).",
    "AudioDeviceMonitor": "See [device discovery](../../Modules/Audio.md#device-discovery-and-hotplug) and [the audio inspector](../../../Examples/Audio/Devices.cpp).",
    "AudioInput": "See [microphone permissions](../../Modules/Audio.md#audio-input), [timestamps](../../Modules/Audio.md#capture-timing) and [the recorder](../../../Examples/Audio/Recorder.cpp).",
    "AudioWriter": "See [stream a WAVE file](../../Modules/AudioWriter.md#stream-a-wave-file) and [the recorder](../../../Examples/Audio/Recorder.cpp).",
    "Image": "Try the [headless edit](../../Modules/Renderer.md#cpu-image-processing) or [webcam filters](../../../Examples/Renderer/Webcam.hpp).",
    "FixedStepAccumulator": "See [fixed-step simulation](../../Modules/Core.md#fixed-step-simulation) and [the replay at two frame rates](../../../Examples/Core/Simulation.cpp).",
    "FrameTimer": "See [the paced window animation](../../../Examples/Window/Animation.cpp) for timed event waits.",
    "Cursor": "Cycle the styles in [PointerModes](../../../Examples/Input/PointerModes.cpp) or map [hit regions](../../Modules/Window.md#custom-window-hit-testing) to shapes.",
    "HitTest": "The [custom frame](../../../Examples/Renderer/CustomFrame.cpp) keeps the close button in the client area and handles all eight resize zones.",
    "TextInput": "See [editing text](../../Modules/Window.md#editing-text) and [the multiline editor](../../../Examples/Renderer/Editor.cpp) for event routing and IME positioning.",
    "TextLayout": "See [editing geometry](../../Modules/Renderer.md#editing-geometry) and [the editor](../../../Examples/Renderer/Editor.cpp) for UTF-8 selection and visual movement.",
    "TextCaret": "Use [editing geometry](../../Modules/Renderer.md#editing-geometry) to distinguish the two visual positions at a line wrap or directional boundary.",
    "Window": "Create a single owner on the main thread. A move keeps the ID and native peer stable. Release any attached renderer before moving or destroying its window. See [the two-window example](../../../Examples/Window/MultipleWindows.cpp) and [platform capabilities](../../Backends/Window.md).",
    "WaitEvent": "Use this for an idle app like [BasicWindow](../../../Examples/Window/BasicWindow.cpp). The main thread sleeps until it can deliver a queued event. A close request leaves the owner alive. Route by `event.Window()` and leave the loop to destroy the owner. Native connection errors throw `std::runtime_error`. For worker signals and deadlines use [WaitEventUntil](#waiteventuntil).",
    "PollEvent": "Use this on the main thread to drain input before drawing each frame, as in [The Crossing](../../../Examples/Renderer/Showcase.cpp). An empty event ends the drain, so the render loop can continue. For an idle application use [WaitEvent](#waitevent) to avoid spinning.",
    "WaitEventUntil": "See [scheduled animation](../../../Examples/Window/Animation.cpp). Recheck the clock while processing input, since a busy queue can delay the timeout.",
    "EventKey": "See [Shortcuts](../../../Examples/Input/Shortcuts.cpp) for physical and logical bindings. Consume committed [text input](../../../Examples/Input/TextInput.cpp) separately.",
    "DialogSelection": "See [native dialogs](../../Modules/Window.md#native-dialogs) for owner, cancellation and error handling and [backend support](../../Backends/Window.md#native-dialogs) for required services.",
    "SaveDiscardCancelDialog": "See [closing an edited document](../../Modules/Window.md#closing-an-edited-document) and the [tested close handler](../../../Examples/Window/Document.hpp).",
    "FileDialogOptions": "See the [file browser](../../../Examples/Window/FileBrowser.cpp). A selection grants no guarantee about later access. Check the subsequent read or write independently.",
    "Renderer": "See [frame ownership and invalidation](../../Modules/Renderer.md#frame-and-resource-contracts), [diagnostics](../../Modules/Renderer.md#diagnose-initialization), [GUI drawing](../../Modules/GUI.md#drawing-an-overlay) and the [backend matrix](../../Backends/Renderer.md).",
    "TableReader": "Use the same reader for successive chunks. Call `Finish` once after the last byte. The [table tests](../../../Tests/DataFormats.cpp) demonstrate splits inside fields.",
}


def ast(build):
    args = ["clang++", "-std=c++23", "-IInclude", "-I" + str(build / "Include"),
            "-DDUNE_GUI=1", "-DDUNE_RENDERER_GUI=1", "-DDUNE_MATH=1", "-DDUNE_RENDERER=1", "-DDUNE_AUDIO=1", "-DDUNE_DATA_FORMATS=1",
            "-fsyntax-only", "-Xclang", "-ast-dump=json", "-Xclang", "-ast-dump-filter=dune",
            "-x", "c++", "-"]
    output = subprocess.check_output(args, input=b"#include <Dune/Dune.hpp>\n").decode()
    decoder = json.JSONDecoder()
    while output.strip():
        node, size = decoder.raw_decode(output)
        if node["kind"] == "NamespaceDecl" and node["name"] == "dune":
            yield node
        output = output[size:].lstrip()


def children(node):
    return node.get("inner", [])


def signature(node, source):
    begin, end = (node["range"][key] for key in ("begin", "end"))
    start = begin["offset"]
    stop = end["offset"] + end["tokLen"]
    raw = source[start:stop].decode()
    if node["kind"] in ("CXXRecordDecl", "ClassTemplateDecl", "ClassTemplatePartialSpecializationDecl", "EnumDecl"):
        raw = raw.split("{", 1)[0]
    elif "Function" in node["kind"] or node["kind"].startswith("CXX"):
        fun = node
        if node["kind"] == "FunctionTemplateDecl":
            fun = next(m for m in children(node) if m["kind"] in ("FunctionDecl", "CXXMethodDecl"))
        for part in children(fun):
            if part["kind"] == "CompoundStmt":
                raw = source[start:part["range"]["begin"]["offset"]].decode()
                if fun["kind"] == "CXXConstructorDecl":
                    raw = raw.split(" : ", 1)[0]
        if fun.get("explicitlyDeleted") and "= delete" not in raw:
            raw += " = delete"
    if node["name"] == "Platform":
        raw = "inline constexpr std::string_view Platform"
    if node["name"] == "Primary" and node.get("type", {}).get("qualType", "").split("::")[-1] == "Modifier":
        raw = "Primary"
    raw = re.sub(r"DUNE_\w+_API |\[\[nodiscard\]\] ", "", raw)
    return " ".join(raw.split())


def contract(node, source):
    start = node["range"]["begin"]["offset"]
    end = node["range"]["end"]["offset"]
    trailing = source[end:].split(b"\n", 1)[0].decode()
    if node["kind"] == "EnumConstantDecl" and b"{" in source[:start].split(b"\n")[-1]:
        return ""
    if "///<" in trailing:
        note = trailing.split("///<", 1)[1].strip()
    else:
        lines = source[:start].split(b"\n")[:-1]
        comments = []
        for line in reversed(lines):
            if not line.strip().startswith(b"///"):
                break
            comments.append(line.strip()[3:].strip().decode())
        note = " ".join(reversed(comments)).replace("@throws", "Throws")
    if node["name"] == "Primary" and node.get("type", {}).get("qualType", "").split("::")[-1] == "Modifier":
        note = "Alias for Super on macOS and Control on Windows and Linux."
    note = re.sub(r"@ingroup \w+ |@code.*@endcode", "", note).strip()
    if not note:
        declaration = signature(node, source)
        if "= delete" in declaration:
            note = "Deleted overload."
        elif node["kind"] == "CXXDestructorDecl":
            note = "Release owned resources."
        elif node["name"] == "operator==":
            note = "Compare all fields for equality."
        elif node["kind"] in ("CXXConstructorDecl", "CXXMethodDecl"):
            if "&&" in declaration:
                note = "Transfer ownership from the source."
            elif "= default" in declaration:
                note = "Copy the shared resource handle."
    return html.escape(note, quote=False).replace("|", "&#124;")


def members(node):
    if node["kind"] == "ClassTemplateDecl":
        node = next(part for part in children(node) if part["kind"] == "CXXRecordDecl")
    public = node.get("tagUsed") == "struct" or node["kind"] == "EnumDecl"
    for member in children(node):
        kind = member["kind"]
        if kind == "AccessSpecDecl":
            public = member["access"] == "public"
        elif public and not member.get("isImplicit") and kind.endswith("Decl") and not kind.endswith("ParmDecl"):
            yield member


def topics(build):
    result = defaultdict(lambda: defaultdict(list))
    for root in ast(build):
        path = Path(root["loc"]["file"])
        source = path.read_bytes()
        key = path.stem
        module = key if key in modules else path.parent.name
        for node in children(root):
            if node["kind"] == "NamespaceDecl" or node.get("parentDeclContextId") or node.get("isImplicit"):
                continue
            if node["kind"] == "CXXRecordDecl" and not node.get("completeDefinition"):
                continue
            result[module, key][node["name"]].append((node, source))
    for path in include.glob("*/*.hpp"):
        if (path.parent.name, path.stem) not in result:
            raise ValueError(f"No public declarations indexed for {path}")
    return result


def code(text):
    return "`" + text.replace("|", "\\|") + "`"


def pages(build):
    index = defaultdict(set)
    by_module = defaultdict(list)
    for (module, key), entries in sorted(topics(build).items()):
        path = f"{module}/{key}"
        header = f"{key}.hpp" if module == key else path + ".hpp"
        link = "CMake/Version.hpp.in" if key == "Version" else "Include/Dune/" + header
        sample, rules = modules[module]
        sample = examples.get(path, sample)
        guide = "Values" if module == "Core" and key in ("Color", "Geometry", "Vector", "Interpolation", "Animation", "Transform") else module
        guide = {"Window/Clipboard": "Clipboard", "Window/Services": "Services", "Window/Tray": "Tray",
                 "Window/Commands": "Commands", "Core/TextBuffer": "TextBuffer", "Renderer/Devices": "Devices",
                 "Renderer/Camera": "Camera", "Audio/Writer": "AudioWriter"}.get(path, guide)
        lines = [f"# {key} · Dune {module}", "", f"[API index](../README.md) · [{guide} guide](../../Modules/{guide}.md) · "
                 f"[{sample} example](../../../Examples/{sample}.cpp)", "",
                 f"Link `Dune::{module}` and include [`<Dune/{header}>`](../../../{link}). {rules}", ""]
        by_module[module].append(f"[{key}]({path}.md)")
        for name, overloads in entries.items():
            label = name if not name.startswith("operator") else "Operator " + {
                "+": "plus", "-": "minus", "*": "multiply", "/": "divide", "+=": "plus assign",
                "-=": "minus assign", "*=": "multiply assign", "/=": "divide assign",
            }[name.removeprefix("operator")]
            target = f"{path}.md#" + label.lower().replace(" ", "-")
            index[name].add((name, target))
            lines += [f"## {label}", ""]
            if name in extra:
                lines += [extra[name], ""]
            for node, source in overloads:
                lines += ["```cpp", signature(node, source), "```", ""]
                note = contract(node, source)
                if note:
                    lines += [note, ""]
                rows = []
                # Clang gives all fields declared together the same source start.
                # Keep the complete declaration once and index every field.
                grouped = {}
                for item in members(node):
                    field = item["name"]
                    index[field].add((name + "::" + field, target))
                    grouped[item["range"]["begin"]["offset"]] = item
                if grouped and node["kind"] == "EnumDecl" and not any(contract(item, source) for item in grouped.values()):
                    lines += [" · ".join(code(signature(item, source)) for item in grouped.values()), ""]
                    continue
                for item in grouped.values():
                    rows.append(f"| {code(signature(item, source))} | {contract(item, source)} |")
                if rows:
                    title = "Enumerator" if node["kind"] == "EnumDecl" else "Member"
                    lines += [f"| {title} | Contract |", "| --- | --- |", *rows, ""]
        yield reference / (path + ".md"), "\n".join(lines)
    lines = ["# Dune API by name", "", "[Developer guide](../README.md) · [Window](Window/Window.md#window) · "
             "[WaitEvent](Window/Event.md#waitevent) · [PollEvent](Window/Event.md#pollevent)", "",
             "All names are in `dune`. Select a symbol to open its declaration and contract. "
             "Members and enumerators link to the enclosing type. Overloads share a heading. "
             "Signatures omit export and usage attributes. A returned `std::expected` contains either the result or an [Error](Core/Error.md#error).",
             "", "## Headers by module", ""]
    for module, headers in by_module.items():
        lines.append(f"* **{module}** · " + " · ".join(headers))
    def section(key):
        return "Destructors" if key.startswith("~") else key[0].upper()

    letters = sorted({section(key) for key in index}, key=lambda label: (len(label), label))
    lines += ["", "## Symbols", "", " · ".join(f"[{letter}](#{letter.lower()})" for letter in letters), ""]
    for letter in letters:
        lines += [f"### {letter}", ""]
        for name in sorted(index, key=str.casefold):
            if section(name) == letter:
                links = [f"[`{label}`]({target})" for label, target in sorted(index[name])]
                lines.append("* " + " · ".join(links))
        lines.append("")
    print(f"Indexed {sum(map(len, index.values()))} qualified names across {sum(map(len, by_module.values()))} headers")
    yield reference / "README.md", "\n".join(lines)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--build", default="Build/Presets/all", type=Path)
    options = parser.parse_args()
    outputs = dict(pages(options.build))
    if options.check:
        outdated = [str(path) for path, content in outputs.items()
                    if not path.exists() or path.read_text() != content]
        outdated.extend(str(path) for path in reference.rglob("*.md") if path not in outputs)
        if outdated:
            raise SystemExit("Stale reference files\n" + "\n".join(outdated))
    else:
        for path, content in outputs.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content)
