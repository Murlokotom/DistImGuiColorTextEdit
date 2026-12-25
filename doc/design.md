# Design of DistImGuiColorTextEdit

## Goal

Wrap the unmodified `goossens/ImGuiColorTextEdit` library as a distimgui **isolated plugin**: a
separate project with a C ABI boundary, its own runtime and allocator, no imports from the host, and
an API made of free functions that look like Dear ImGui calls (`ImGuiColorTextEdit::ShowEditor`).

The first question was whether an isolated plugin can host a widget whose implementation is built on
Dear ImGui internals. The upstream `TextEditor.cpp` includes `imgui.h` and `imgui_internal.h`, touches
`ImGuiWindow` fields (`InnerRect`, `ScrollbarY`, `DC.NavLayersActiveMaskNext`, `Viewport->ID`), uses
child windows, popups, tooltips, keyboard/mouse state, the font atlas and `ImDrawList`. An isolated
plugin has no access to the host's Dear ImGui instance or symbols.

## Chosen architecture: a private Dear ImGui inside the plugin

The plugin compiles a **private, hidden copy of Dear ImGui** (the same pinned docking 1.93.1 tree
distimgui uses) together with the unmodified `TextEditor.cpp`. Two separate copies of Dear ImGui
exist in memory: the host's context and the plugin's context. They never share a pointer, a draw
list or an allocation; they meet only in the plugin's C ABI.

Each editor handle owns:

- a private `ImGuiContext` and font atlas (`TextEditor` is created while this context is current);
- input state tracking (last key/button/mouse state) to feed private Dear ImGui only with changes;
- a `changes` counter incremented by `TextEditor::SetChangeCallback`.

`ShowEditor` is the bridge between the host frame and the private frame:

1. **Input snapshot.** `host->io_get_state` fills `distimgui_input_state` from the host's current
   Dear ImGui IO: focus, display size and framebuffer scale, delta time, time, mouse position and
   buttons, wheel, `key_down[256]` for `ImGuiKey_NamedKey_BEGIN..`, and the UTF-8 text queued this
   frame (`InputQueueCharacters`). The plugin feeds the private IO with `AddMousePosEvent`,
   `AddMouseButtonEvent`, `AddMouseWheelEvent`, `AddKeyEvent`, `AddFocusEvent` and
   `AddInputCharactersUTF8`. Events are submitted only when the state changed: repeated mouse-position
   events would trigger Dear ImGui's input trickling and defer typed text to the next frame.
2. **Private frame.** `NewFrame`; a transparent full-screen host window is opened with
   `NoDecoration | NoBackground | NoMove | NoSavedSettings | NoNav | NoFocusOnAppearing`; the cursor
   is placed at the host's `get_cursor_screen_pos`; `TextEditor::Render(title, size, child_flags,
   window_flags)` runs; the window ends and the private frame is rendered.
3. **Textures.** Every `ImTextureData` request (font atlas create/update/destroy) is forwarded to the
   host's texture services. The host texture id is stored in the private `ImTextureData::TexID`, so
   the private draw commands carry the host id.
4. **Mesh submission.** For each private `ImDrawList` command the plugin computes the vertex span
   (`max index + 1`) and calls `host->draw_mesh(verts, vertex_count, indices32, index_count,
   texture, clip_rect)`. The host appends the triangles to its current window draw list with the
   referenced texture and clip rectangle. Positions are already in host screen coordinates because
   the host's cursor position was used as the private window position.
5. **Result.** `ShowEditor` returns the document-changed flag from `TextEditor::Render`.

Clipboard: the private `ImGuiPlatformIO` clipboard callbacks call `io_get_clipboard` and
`io_set_clipboard`, so `Copy`, `Cut` and `Paste` exchange text with the host clipboard.

Destroying an editor releases the remaining host textures (font atlas), deletes the `TextEditor`,
destroys the private context and deletes the instance. On plugin shutdown all remaining editors are
destroyed. The plugin exports only `distimgui_plugin_export_v1`; the private Dear ImGui symbols are
not exported (`-Wl,--exclude-libs,ALL`, hidden visibility, static libstdc++/libgcc).

## Host services version 4

The private Dear ImGui needs two capabilities that host services v3 did not offer. They were added
to distimgui as version 4 (append-only fields at the end of `distimgui_host_services`):

| Service | Purpose |
|---|---|
| `io_get_state` | snapshot of input/display/time for a plugin that runs its own UI logic |
| `io_get_clipboard`, `io_set_clipboard` | text clipboard exchange |
| `draw_mesh` | append a triangle mesh with a host texture and clip rect to the current host draw list |

A plugin built against v4 is refused by a v3 host (`services_min = 4`). An older plugin (for
example services 2..3) still loads into a v4 host: the table is append-only, so the loader checks
`host_version >= services_min` and no longer rejects a newer host against an older `services_max`.

## API mapping

`include/distimgui_colortextedit/colortextedit.hpp` is header-only and C++17. Every function builds
one distimgui tunnel call on module `colortextedit` with positional arguments (ints, strings, vec2,
float, `BUF` output buffers). It hides all upstream types: `TextEditor`, `Palette`, `Language`,
`DocPos`, `Document`, `Cursor`, `Transaction`, callbacks. Canvases:

- lifecycle: `CreateEditor`, `DestroyEditor`;
- display: `ShowEditor`, `SetFocus`;
- text: `SetText`, `GetText`, `IsEmpty`, `GetLineCount`, `GetLineText`, `GetSectionText`;
- language: `GetLanguageNames`, `SetLanguage`, `SetLanguageByExtension`, `GetLanguageName`;
- palette: `GetPaletteColorCount`, `SetDarkPalette`, `SetLightPalette`, `SetPaletteColor`,
  `GetPaletteColor`;
- configuration: tab size, insert spaces, line spacing, word wrap, read-only, carets, auto-indent,
  whitespace, line numbers, minimap, current line highlight, matching brackets, code block lines,
  paired glyphs, folding, overwrite, smooth scrolling;
- editing: undo/redo/cut/copy/paste/select all/clear cursors, cursor position, scroll to line,
  markers, squiggles, change counter.

String outputs go into a host-owned buffer; `ReadString` retries once with a heap buffer sized from
the returned length. Integer arguments passed to a tunnel call are stored in a vector that outlives
`exec()`, because tunnel arguments are pointers to caller storage.

## Limits and future work

- Callbacks that expose editor internals (custom caret/line-number renderers, decorators, context
  menus, autocomplete providers, transaction callbacks, language registration) are not exposed;
  `GetChangeCount` replaces the change callback.
- One Dear ImGui context and one font atlas per editor; many editors mean many atlases.
- The plugin requires host services v4 and an in-process host. The broker shim (process isolation)
  has no `io_get_state`/`draw_mesh` yet; running the editor across the broker would need INTERACT
  round trips for the input snapshot and a mesh transport, which is a candidate for a later stage.
- The private Dear ImGui version is pinned to the distimgui pin; keep both in step.
