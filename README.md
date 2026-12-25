# DistImGuiColorTextEdit

[ImGuiColorTextEdit](https://github.com/goossens/ImGuiColorTextEdit) packaged as an **isolated
widget plugin** for [distimgui](../distributed_imgui). The plugin is a separate project: it does not
modify the upstream editor and is not part of distimgui.

The upstream sources live unmodified in `third_party/ImGuiColorTextEdit` (pinned commit, see
`third_party/VENDOR-ImGuiColorTextEdit.md`). Above them sits a thin abstraction layer that exposes
free functions in the `ImGuiColorTextEdit` namespace — `ShowEditor`, `SetText`, `SetLanguage`,
`SetDarkPalette`, ... — instead of the editor's C++ classes. Every class, container and allocation
stays inside the plugin; the host sees an integer editor handle, plain values and a caller-owned
string buffer.

## How it works

`ImGuiColorTextEdit` is not a self-contained widget: it draws through a full Dear ImGui context
(child windows, popups, draw list, fonts, keyboard state). An isolated plugin may not link the host's
Dear ImGui, so the plugin compiles **its own private, hidden copy of Dear ImGui** (same pinned
version as distimgui) and the unmodified `TextEditor.cpp` into the plugin shared library. Each
editor owns a private `ImGuiContext` and font atlas. When the host calls `ShowEditor`, the plugin:

1. takes a snapshot of the host's input and display state through host services v4 (`io_get_state`):
   mouse, buttons, wheel, keys, text, focus, time, display size and scale;
2. runs its private ImGui frame, placing the editor at the host's cursor position and size;
3. uploads or updates the private font atlas through the host's texture services (`texture_create`,
   `texture_update`, `texture_destroy`);
4. appends the resulting draw lists to the host's current window as triangle meshes through
   `draw_mesh` (with the host texture and clip rectangle per command);
5. returns whether the document changed.

Clipboard operations go through `io_get_clipboard` / `io_set_clipboard`. Nothing allocated by the
plugin is freed by the host and vice versa; the plugin links its C++ runtime statically (the same
`libwinpthread` dependency as distimgui's own isolated plugins) and exports only
`distimgui_plugin_export_v1`.

The plugin is an isolated plugin in the distimgui sense: its import table contains no `imgui`,
`dist_imgui` or host executable dependency (`editor_no_host_imports` checks this). It currently
needs **distimgui host services version 4**; a host with an older table is refused with a reason.

## Layout

```
include/distimgui_colortextedit/colortextedit.hpp   host-side ImGui-like API (header-only)
src/plugin.cpp                                      plugin export, tunnel adapters, private ImGui frame
third_party/ImGuiColorTextEdit/                     unmodified upstream sources
tests/editor_smoke/                                 host test: render, text, language, palette, input, undo
examples/editor_demo/                               interactive GLFW + OpenGL 3 demo
cmake/VendorImgui.cmake                             pinned private Dear ImGui download
tools/check_isolated.py                             import/dependency check for the plugin binary
```

## Building

Requirements: the same toolchain as distimgui (Windows MinGW-w64 UCRT64 GCC 16+ / Clang 23+, CMake
4.5+, Ninja) and an installed distimgui with host services v4.

```bash
# in the distimgui checkout
cmake --build build/mingw-debug
cmake --install build/mingw-debug --prefix /path/to/distimgui

# here
cmake -S . -B build -G Ninja -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

The private Dear ImGui sources are downloaded once into `build/_vendor/imgui` (pinned URL and
sha256 in `cmake/VendorImgui.cmake`). If `DISTIMGUI_VENDOR_CACHE` is set and already holds the
matching `imgui/src/imgui-144727fa...` tree, it is reused; `-DDISTIMGUICT_IMGUI_SOURCE_DIR=<dir>`
points at an existing checkout directly.

The demo is `build/examples/editor_demo.exe`; pass the plugin DLL path when it is not in the current
directory:

```bash
./build/examples/editor_demo.exe ./build/src/libdistimgui_colortextedit_plugin.dll
```

## Using it from a host

```cpp
#include "distimgui_colortextedit/colortextedit.hpp"

// after distimgui_loader_plugin_init() succeeded:
int editor = ImGuiColorTextEdit::CreateEditor();
ImGuiColorTextEdit::SetLanguage(editor, "C++");
ImGuiColorTextEdit::SetText(editor, source);

// inside a frame, inside an open host window:
bool changed = ImGuiColorTextEdit::ShowEditor(editor, "source", ImVec2(0.0f, -30.0f));
if (changed) { /* GetChangeCount(editor) also tracks changes */ }

ImGuiColorTextEdit::DestroyEditor(editor);
```

The public header includes `imgui.h` because the API speaks Dear ImGui types and flags, like
`ShowEditor(editor, title, size, child_flags, window_flags)`, `SetReadOnlyEnabled`,
`SetShowLineNumbersEnabled`, `SetWordWrapEnabled`, `SetTabSize`, `SetLineSpacing`,
`SetCursor`, `GetCursorPosition`, `Undo`/`Redo`/`Cut`/`Copy`/`Paste`, `AddMarker`/`AddSquiggle`,
`GetLanguageNames`, `GetLanguageName`, `SetDarkPalette`/`SetLightPalette`, `SetPaletteColor`,
`GetPaletteColor`, `ScrollToLine`, `GetChangeCount`. `GetText`, `GetLineText`, `GetSectionText`,
`GetLanguageName` and `GetLanguageNames` copy into host-owned buffers. The full list of tunnel
widgets and signatures is in the plugin manifest (`distimgui_loader_plugin_manifest`).

Change callbacks are not passed across the C ABI; the plugin attaches its own callback to the
editor and exposes a monotonic `GetChangeCount(editor)`. Upstream callbacks that receive editor
internals (decorators, custom caret/line-number renderers, popup menus, autocomplete providers,
language registration) are not exposed in this version.

## Tests

| Test | What it proves |
|---|---|
| `editor_smoke` | the plugin is refused on host services v3 and loads on v4; the editor renders through `draw_mesh` (hash `3891cd14`, 796 vertices, 2 host textures); text, line and section round-trips; language selection and palette; typing characters and pressing Enter reach the document; frames stay stable; undo; two independent editors; shutdown leaves the host running |
| `editor_no_host_imports` | the plugin binary depends on no `imgui`, `dist_imgui` or host library |

## Updating upstream

Replace `third_party/ImGuiColorTextEdit` with a newer checkout, keep the files byte-identical, and
update the commit in `third_party/VENDOR-ImGuiColorTextEdit.md` and the private Dear ImGui pin in
`cmake/VendorImgui.cmake` together with distimgui's `cmake/vendor_pins.cmake`.

## License

The plugin wrapper is MIT (see `LICENSE`). The upstream editor is MIT (`third_party/ImGuiColorTextEdit/LICENSE`).
