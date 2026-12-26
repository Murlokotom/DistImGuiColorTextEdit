# Design of DistImGuiColorTextEdit

> **Modes:** this document describes the `IPLUGIN` (isolated DLL + C ABI + UI tunnel) architecture.
> The same repository also builds `STATIC` and `SHARED` modes, where the unmodified upstream code is
> linked to the host runtime and calls the host Dear ImGui directly; one public header selects the
> mode with `*_STATIC`/`*_SHARED`/`*_IPLUGIN` macros. See the repository README and
> `distributed_imgui/doc/16-plugin-isolation.md`.

## Goal

Wrap the unmodified `goossens/ImGuiColorTextEdit` library as a distimgui **isolated plugin**: a
separate project with a C ABI boundary, its own runtime and allocator, no imports from the host, and
an API made of free functions that look like Dear ImGui calls (`ImGuiColorTextEdit::ShowEditor`).

The first question was whether an isolated plugin can host a widget whose implementation is built on
Dear ImGui internals. The upstream `TextEditor.cpp` includes `imgui.h` and `imgui_internal.h`, touches
`ImGuiWindow` fields (`InnerRect`, `ScrollbarY`, `DC.NavLayersActiveMaskNext`, `Viewport->ID`), uses
child windows, popups, tooltips, keyboard/mouse state, fonts and `ImDrawList`. An isolated plugin has
no access to the host's Dear ImGui symbols, so the tunnel was extended instead of embedding a copy
of Dear ImGui in the plugin.

## Chosen architecture: the UI tunnel

No Dear ImGui source is compiled or linked into the plugin. `TextEditor.cpp` is compiled unmodified
against the host's Dear ImGui **headers** for types, enums and flags (from the installed distimgui
package). `src/imgui_tunnel_shim.cpp` defines the `ImGui::` functions, global `GImGui` context
pointer and `ImDrawList` / `ImFont` methods that `TextEditor.cpp` references (the list is exactly
what the linker asks for with `-Wl,--no-undefined`), and implements each one by calling
`distimgui_host_services::ui` — the UI tunnel of host services version 5 declared in
`include/host/distimgui_ui_tunnel.h`.

The tunnel runs every operation on the host's own Dear ImGui context and current window, inside the
host frame:

- child windows, popups, tooltips, disabled blocks, buttons, `InputText`, `TextUnformatted`;
- layout/window setup (`SameLine`, `SetNextItemWidth`, `SetNextWindow*`, scroll setters, cursor,
  focus, mouse cursor, `BringWindowToDisplayFront`);
- queries (content region, cursor, scroll, window rect, frame/text line heights, font size, time,
  scrollbar rect, `CalcTextSize`, colors, style push/pop, ID push/pop);
- input queries (`IsItem*`, `IsWindow*`, `IsMouse*`, `IsKey*`, `Shortcut`);
- draw-list primitives (`AddRect*`, `AddLine`, `AddCircle*`, `AddTriangle`, `AddText`, glyphs,
  `PushClipRect`/`PopClipRect`).

Widgets read some Dear ImGui structures directly (`ImGuiIO` fields, `ImGuiStyle` fields,
`ImFont::EllipsisChar`, `ImGuiWindow::InnerRect`/`ScrollbarY`/`ParentWindow`, `ImGuiContext::
NavCursorVisible`/`PlatformImeData`). The shim keeps raw storage for these structures (constructed by
nothing: no Dear ImGui code is linked) and fills the fields from `ui->get_frame_state` at the start of
`ShowEditor` and after every host window transition (child, popup, tooltip): style, font metrics,
window inner rect, scrollbars, viewport id, clip rect, queued UTF-8 text converted into
`io.InputQueueCharacters`. `ImDrawList` is a local object whose methods call the tunnel primitives
and whose `_ClipRectStack` mirrors `PushClipRect`/`PopClipRect` and the host's clip rect. At the end
`io.WantCaptureMouse` is copied back to the host with `ui->set_want_capture_mouse`.

Clipboard: `ImGui::GetClipboardText`/`SetClipboardText` use the host services v4 clipboard functions
(`io_get_clipboard`/`io_set_clipboard`).

## Plugin side

`src/plugin.cpp` keeps the same tunnel table as before (module `colortextedit`, integer editor
handles, typed arguments by value, `BUF` output buffers). An `EditorInstance` holds only a
`TextEditor*` and a change counter; `ShowEditor` calls `ImGuiTunnel_BeginFrame()`,
`TextEditor::Render()` and `ImGuiTunnel_EndFrame()`. All classes, containers and allocations stay
inside the plugin; the host sees primitives and copies output strings into its own buffers.

`include/distimgui_colortextedit/colortextedit.hpp` is the host-side ImGui-like API (C++17,
header-only): lifecycle, `ShowEditor`, `SetFocus`, text, language, palette, configuration, editing,
markers, squiggles and `GetChangeCount`. It builds one tunnel call per function.

## Host services version 5

The UI tunnel was added in distimgui as services version 5: `distimgui_host_services` gained one
appended pointer, `const distimgui_ui_tunnel* ui`, whose table and frame-state struct live in
`include/host/distimgui_ui_tunnel.h`. The loader treats the services table as append-only, so older
plugins (v2..v4) still load into a v5 host; this plugin declares services 5..5 and is refused by
older hosts with a clear reason (verified in `editor_smoke`). The table is also appended to the host
services version 4 that already existed (input snapshot `io_get_state`, clipboard, `draw_mesh`).

## Limits and future work

- UI tunnel v3 made `InputText` host-buffer owned (`input_text` / `input_text_result`) and the
  value-based widgets use result structs, so no plugin callback or buffer pointer crosses the
  boundary for the widgets the editor uses. The broker process serves the UI tunnel over IPC
  (`UI_CALL`/`UI_REPLY`, `tests/broker_area` in DistVisualNodeSystem, `tests/richmd_broker` in
  DistImGuiRichMd); this editor's tests run in-process.
- One fake IO state is shared by all editors. Two visible editors in the same host frame would both
  consume the same queued text characters; a single focused editor per frame is supported.
- `PlatformImeData` written by the upstream code is captured in the shim's fake context and not
  forwarded to the host IME yet.
- Callbacks that expose editor internals (custom caret/line-number renderers, decorators, context
  menus, autocomplete providers, transaction callbacks, language registration) are not exposed;
  `GetChangeCount` replaces the change callback.
- The plugin compiles against the host's installed Dear ImGui headers; the host and plugin must use
  the same Dear ImGui version.
