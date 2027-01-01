# DistImGuiColorTextEdit

[ImGuiColorTextEdit](https://github.com/goossens/ImGuiColorTextEdit) as a **distimgui** widget
plugin. The plugin is a separate project: it does not modify the upstream editor and is not part of
distimgui.

The plugin builds in three independent modes from the same sources and the same public header:

| Mode | Option | Output | How it draws |
|---|---|---|---|
| Static | `STATIC` | `libdistimgui_colortextedit_static.a` | calls the host Dear ImGui directly |
| Shared | `SHARED` | `libdistimgui_colortextedit_shared.dll` + import lib | calls the host shared runtime directly |
| Isolated | `IPLUGIN` | `libdistimgui_colortextedit_iplugin.dll` | isolated C ABI + host services 5..5 + UI tunnel v6 |

All three options default to `ON`; all enabled modes build together with distinct names.

## Public header and modes

One header, `include/distimgui_colortextedit/colortextedit.hpp`, selects its implementation with a
compile definition:

- `DISTIMGUICOLORTEXTEDIT_STATIC` or `DISTIMGUICOLORTEXTEDIT_SHARED`: calls the linked plugin
  library directly. The library is mandatory (a missing library is a link error).
- `DISTIMGUICOLORTEXTEDIT_IPLUGIN` (also the default when no mode macro is defined): calls the
  plugin through the widget tunnel and UI tunnel; calls are no-ops/default values when the plugin is
  not loaded.

The header exposes free functions in the `ImGuiColorTextEdit` namespace: `ShowEditor`, `SetText`,
`SetLanguage`, `SetDarkPalette`, `Undo`, ... Editor instances are opaque integer handles; all classes,
containers and memory stay inside the plugin.

Common lifecycle functions in every mode:

- `ImGuiColorTextEdit::Available()` — true in STATIC/SHARED; checks that the `colortextedit` module
  is loaded in IPLUGIN;
- `ImGuiColorTextEdit::Initialize()` — in STATIC/SHARED registers the `colortextedit` tunnel table
  idempotently (for Lua/IPLUGIN dispatch) and returns true; returns `Available()` in IPLUGIN;
- `ImGuiColorTextEdit::Shutdown()` — no-op in all modes.

`ShowEditor` draws in the host's current window at the current cursor position in all modes.

**Font requirement:** the upstream editor uses a fixed character grid measured from `#`, so it
requires a monospace font. Proportional fonts (for example Roboto) render with misplaced glyphs and
drifting caret/mouse positions; this is the upstream design, not a plugin bug. See
doc/usage.md section 1.4 for details, including why FreeType and stb_truetype metrics differ.

## How it works

The upstream `TextEditor.cpp` is compiled unmodified against the host's Dear ImGui headers:

- in `STATIC`/`SHARED` its `ImGui::` calls resolve to the host runtime linked by the plugin, and the
  free functions in `colortextedit.hpp` call the linked `TextEditor` class directly (no tunnel
  serialization is used);
- in `IPLUGIN` `src/imgui_tunnel_shim.cpp` implements the `ImGui::` functions and `ImDrawList`
  methods through `distimgui_ui_tunnel` (host services range 5..5, UI tunnel v6), executed on the
  host's context by the host services.

### Direct upstream API

In `STATIC`/`SHARED` the original upstream API is available as well. The unmodified public headers
are installed under `include/ImGuiColorTextEdit/` (for example `TextEditor.h`,
`TextEditorLanguages.h`, `languages/`, `extras/`), and the plugin target propagates both
`include/` and `include/ImGuiColorTextEdit/`. A consumer can therefore use either the wrapper or
the original classes. Upstream documentation: [README](https://github.com/goossens/ImGuiColorTextEdit/blob/master/README.md)
and [docs](https://github.com/goossens/ImGuiColorTextEdit/tree/master/docs).

```cpp
#include "TextEditor.h"          // or "ImGuiColorTextEdit/TextEditor.h"

TextEditor editor;
editor.SetText("int main() { return 0; }\n");
```

The wrapper handles are still the same integers (`CreateEditor`, `DestroyEditor`, ...) and remain
compatible with existing code; internally they own a real `TextEditor`. Upstream headers are
only installed when `STATIC` or `SHARED` is enabled.

In IPLUGIN mode the plugin links its C++ runtime statically, exports
`distimgui_plugin_export_v1`, imports no host `imgui`/`dist_imgui` symbol and can be built by a
different compiler. STATIC/SHARED require the same compiler ID/version, CRT and ABI as the host
package; SHARED requires `SINGLE_SHARED` or `SEPARATED_SHARED`.

## Layout

```
include/distimgui_colortextedit/colortextedit.hpp   single public header (mode-aware)
src/plugin.cpp                                      plugin implementation and tunnel adapters
include/ImGuiColorTextEdit/ (installed, direct)     unmodified upstream public headers
src/imgui_tunnel_shim.cpp/.h                        ImGui:: adapter for IPLUGIN only
third_party/ImGuiColorTextEdit/                     unmodified upstream sources
tests/editor_smoke/                                 common test source built per enabled mode
tests/editor_smoke/ + tools/check_parity.py         parity across modes
examples/editor_demo/                               common demo source built per enabled mode
tools/check_isolated.py                             no-host-imports check for the IPLUGIN DLL
cmake/DistImGuiColorTextEditConfig.cmake.in         installed package
```

## Building against an installed distimgui

First build/install distimgui (the reference host is `SINGLE_SHARED` + `OPENGL3_GLFW` +
`IPLUGIN_SUPPORT=ON`). Then:

```bash
cmake -S . -B build -G Ninja -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

Options: `-DSTATIC=ON|OFF`, `-DSHARED=ON|OFF`, `-DIPLUGIN=ON|OFF`,
`-DDISTIMGUICT_BUILD_TESTS=ON|OFF`, `-DDISTIMGUICT_BUILD_EXAMPLES=ON|OFF`.

The CMake configure validates the host package:

- `STATIC`/`SHARED`: host compiler ID/version must match;
- `SHARED`: host packing must be `SINGLE_SHARED` or `SEPARATED_SHARED`;
- `IPLUGIN`: host package must have `DistImgui_IPLUGIN_SUPPORT=ON`.

Examples are `editor_demo_static`, `editor_demo_shared` and `editor_demo_iplugin` (IPLUGIN takes the
plugin DLL path; in-tree builds copy all required DLLs next to the executable).

## Consuming from CMake

```cmake
find_package(DistImgui CONFIG REQUIRED)
find_package(DistImGuiColorTextEdit CONFIG REQUIRED)

target_link_libraries(app PRIVATE DistImGuiColorTextEdit::plugin_static) # or plugin_shared / plugin_iplugin
```

The target propagates the mode macro (`DISTIMGUICOLORTEXTEDIT_STATIC` / `_SHARED` / `_IPLUGIN`).
For IPLUGIN, load the DLL through `distimgui_loader_plugin_init()` as usual (the plugin declares
host services range 5..5 and requires UI tunnel v6; current host services v7 is append-only
compatible).

## Tests

| Test | What it proves |
|---|---|
| `editor_smoke_static`, `editor_smoke_shared`, `editor_smoke_iplugin` | text, line and section round-trips; language selection and palette; rendering (mesh and font atlas); typing and Enter reach the document; stable frames; undo; independent editors; shutdown; IPLUGIN also checks manifest and host services refusal |
| `editor_no_host_imports` | the IPLUGIN DLL imports no `imgui`/`dist_imgui` symbol |
| `editor_mode_parity` | all built modes produce the same functional signature (vertices, textures, text bytes, change counter) |

## Updating upstream

Replace `third_party/ImGuiColorTextEdit` with a newer checkout, keep the files byte-identical and
update `third_party/VENDOR-ImGuiColorTextEdit.md`. If new upstream code calls additional Dear ImGui
functions, add them to `src/imgui_tunnel_shim.cpp` and to the UI tunnel in distimgui.

## License

The plugin wrapper is MIT (see `LICENSE`). The upstream editor is MIT
(`third_party/ImGuiColorTextEdit/LICENSE`).


## Runner, screenshots and calls without the plugin header

The host can manage the window, visual/font drivers, plugin lifetime and screenshots through
`distimgui::Runner` (`include/sdk/distimgui_runner.hpp`):

```cpp
distimgui::RunnerParams params;       // empty backend: first registered (DX11_WIN32 on Windows, OPENGL3_GLFW on Linux)
params.font_driver = "stb_truetype";   // or "freetype"
params.show_gui = [&] {
    if (ImGui::Button("Screenshot")) runner.RequestScreenshot("shot.bmp");
    // ... draw the plugin window through the plugin's public API ...
};
distimgui::Runner runner(params);
runner.Initialize();
runner.LoadPlugin("libdistimgui_<name>_iplugin.dll");
// runner.RequestBackend("DX11_WIN32"); runner.RequestFontDriver("freetype");
runner.Run();
```

Screenshots use `distimgui_display_screenshot(display, path)` / `LastScreenshot` (BMP file or RGBA
buffer) and work on both OpenGL and Direct3D 11 backends.

Without including the plugin header, the host calls plugin functions by name through the widget
tunnel with `distimgui::client::Call` (`include/sdk/distimgui_client.hpp`). In `STATIC`/`SHARED`
the same interface works after `ImGuiColorTextEdit::Initialize()` registers the tunnel table; in
`IPLUGIN` the loader installs the backend and the JSON manifest can additionally be inspected with
`distimgui::manifest::Document` (`distimgui_manifest.hpp`):

```cpp
distimgui::client::Call call("<module>", "<Function>");
call.i(&handle).str("argument");
int result = 0;
if (call.exec(&result) != DISTIMGUI_CALL_OK) { /* call.error() */ }
```

The [distimgui](https://github.com/Murlokotom/distimgui) host documentation describes the
plugin-side UI tunnel shim and the Runner/display/screenshot helpers.

## Releases

Version tags (`v<version>`) trigger the GitHub Actions release workflow. Each release attaches:

- source archives (`-source.zip` and `-source.tar.gz`);
- isolated-module archives for Windows x64 (`.zip`) and Linux x64 (`.tar.gz`) containing the
  `IPLUGIN` library, the public header, `LICENSE` and `README.md`.

The `IPLUGIN` library statically includes the C/C++ runtime and bundled helper libraries; on Windows
it imports only Windows system DLLs, and on Linux it depends only on the standard system C/math
runtime. `STATIC`/`SHARED` use the host's compiler, shared CRT, ABI and Dear ImGui headers.

## Acknowledgements

- [ImGuiColorTextEdit](https://github.com/goossens/ImGuiColorTextEdit) — the upstream text editor
  and its [documentation](https://github.com/goossens/ImGuiColorTextEdit/tree/master/docs).
- [Dear ImGui](https://github.com/ocornut/imgui) — the UI library used by the editor and the host.
- [distimgui](https://github.com/Murlokotom/distimgui) — the host runtime, plugin infrastructure
  and helper library this project is built for.
