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
Dear ImGui, so the plugin extends **the tunnel instead of embedding Dear ImGui**:

- upstream `TextEditor.cpp` is compiled unmodified against the host's Dear ImGui **headers** for
  types, enums and flags only (`src/CMakeLists.txt`); no Dear ImGui `.cpp` file is compiled into or
  linked into the plugin;
- `src/imgui_tunnel_shim.cpp` defines the `ImGui::` functions and `ImDrawList` methods that
  `TextEditor.cpp` references (child windows, popups, tooltips, buttons, `InputText`, layout,
  keyboard/mouse queries, style/color helpers, draw primitives, clipboard) and forwards every one of
  them to the host through the **UI tunnel** (`distimgui_ui_tunnel`, host services version 5);
- the host executes those calls on its own Dear ImGui context and current window inside its frame, so
  the editor draws directly into the host's draw list with the host's font, layout, input and
  clipping. Nothing is rendered in a second ImGui instance and no host pointer is kept.

The complete usage guide (host-side API, an example for every function, tunnel notes and broker
calls) is in [`doc/usage.md`](doc/usage.md).

`ShowEditor` therefore only runs `TextEditor::Render()` inside the host window. Before the call the
shim snapshots the host frame state (`get_frame_state`: `ImGuiIO` fields, `ImGuiStyle` values, font
metrics, current window `InnerRect`/scrollbars, viewport, clip rect and the queued UTF-8 text that
`TextEditor` reads from `io.InputQueueCharacters`); after every host window transition
(`BeginChild`/`EndChild`, popups, tooltips) it refreshes the fake window and clip stack; at the end it
copies `io.WantCaptureMouse` back to the host. Clipboard goes through the host services
`io_get_clipboard`/`io_set_clipboard`.

Nothing allocated by the plugin is freed by the host and vice versa; the plugin links its C++ runtime
statically (the same `libwinpthread` dependency as distimgui's own isolated plugins) and exports only
`distimgui_plugin_export_v1`. It currently needs **distimgui host services version 5** (UI tunnel);
a host with an older table is refused with a reason.

## Layout

```
include/distimgui_colortextedit/colortextedit.hpp   host-side ImGui-like API (header-only)
src/plugin.cpp                                      plugin export and tunnel adapters
third_party/ImGuiColorTextEdit/                     unmodified upstream sources
tests/editor_smoke/                                 host test: render, text, language, palette, input, undo
examples/editor_demo/                               interactive GLFW + OpenGL 3 demo
src/imgui_tunnel_shim.cpp/.h                        ImGui:: adapter over the host UI tunnel
tools/check_isolated.py                             import/dependency check for the plugin binary
```

## Building

Requirements: the same toolchain as distimgui (Windows MinGW-w64 UCRT64 GCC 16+ / Clang 23+, CMake
4.5+, Ninja) and an installed distimgui with host services v5 and its Dear ImGui headers.

```bash
# in the distimgui checkout
cmake --build build/mingw-debug
cmake --install build/mingw-debug --prefix /path/to/distimgui

# here
cmake -S . -B build -G Ninja -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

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
| `editor_smoke` | the plugin is refused on host services v3 and loads on v5; the editor renders into the host's draw list through the UI tunnel (hash `d76e3c31`, 466 vertices, host font atlas); text, line and section round-trips; language selection and palette; typing characters and pressing Enter reach the document; frames stay stable; undo; two independent editors; shutdown leaves the host running |
| `editor_no_host_imports` | the plugin binary depends on no `imgui`, `dist_imgui` or host library |

## Updating upstream

Replace `third_party/ImGuiColorTextEdit` with a newer checkout, keep the files byte-identical, and
update the commit in `third_party/VENDOR-ImGuiColorTextEdit.md`. If the new upstream revision calls
additional Dear ImGui functions, add them to `src/imgui_tunnel_shim.cpp` and to the UI tunnel in
distimgui (`include/host/distimgui_ui_tunnel.h`, `src/host_services/ui_tunnel.cpp`): the linker
(`-Wl,--no-undefined`) reports exactly which symbols are missing. The host's Dear ImGui version must
match the headers the plugin compiles against.

## License

The plugin wrapper is MIT (see `LICENSE`). The upstream editor is MIT (`third_party/ImGuiColorTextEdit/LICENSE`).
