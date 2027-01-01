# Using DistImGuiColorTextEdit

`DistImGuiColorTextEdit` packages the widget library as a **distimgui** widget plugin. The host
application can call the free functions declared in `distimgui_colortextedit/colortextedit.hpp`
(integer handles, plain values and `std::string`s), or in `STATIC`/`SHARED` include and use the
original upstream `TextEditor` class directly.

The same header and library sources build in three independent modes:

| Mode | CMake target | Library | Header macro |
|---|---|---|---|
| Static | `DistImGuiColorTextEdit::plugin_static` | `libdistimgui_colortextedit_static.a` | `DISTIMGUICOLORTEXTEDIT_STATIC` |
| Shared | `DistImGuiColorTextEdit::plugin_shared` | `libdistimgui_colortextedit_shared.dll` | `DISTIMGUICOLORTEXTEDIT_SHARED` |
| Isolated | `DistImGuiColorTextEdit::plugin_iplugin` | `libdistimgui_colortextedit_iplugin.dll` | `DISTIMGUICOLORTEXTEDIT_IPLUGIN` |

If no mode macro is defined the header defaults to `IPLUGIN` (calls are no-ops/default values when
the plugin is not loaded). `STATIC`/`SHARED` require the linked library; their wrappers call the
linked `TextEditor` class directly and the host Dear ImGui runtime directly. `IPLUGIN` uses the C
ABI, host services range 5..5 (current host services v7 is append-only compatible) and UI tunnel v6;
its tunnel module is `colortextedit`. The tunnel table is also registered in `STATIC`/`SHARED` by
`Initialize()` for Lua and IPLUGIN-style dispatch; the direct wrappers do not use it. Upstream
documentation for the original API: [ImGuiColorTextEdit docs](https://github.com/goossens/ImGuiColorTextEdit/tree/master/docs)
and [README](https://github.com/goossens/ImGuiColorTextEdit/blob/master/README.md).

| Item | Value |
|---|---|
| Public header | `distimgui_colortextedit/colortextedit.hpp` (C++17, header-only) |
| Upstream headers (STATIC/SHARED) | installed under `include/ImGuiColorTextEdit/` (`TextEditor.h`, `languages/`, `extras/`) |
| Library names | `libdistimgui_colortextedit_static.a`, `libdistimgui_colortextedit_shared.dll`, `libdistimgui_colortextedit_iplugin.dll` |
| Tunnel module name (IPLUGIN) | `colortextedit` |
| Host services (IPLUGIN) | services range **5..5** (current host v7 compatible) with UI tunnel version **6** |
| Lifecycle | `Available()`, `Initialize()`, `Shutdown()` in every mode |
| Manifest (IPLUGIN) | `distimgui_loader_plugin_manifest()`: module `colortextedit`, services 5..5, 70 widgets |

## 1. Interface in the host application (distimgui side)

### 1.1 Build and link

The host consumes the installed distimgui and plugin CMake packages:

```cmake
find_package(DistImgui CONFIG REQUIRED)
find_package(DistImGuiColorTextEdit CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE
    DistImGuiColorTextEdit::plugin_static)   # or plugin_shared / plugin_iplugin
```

The plugin target propagates its mode macro and the required distimgui runtime/tool dependencies.
In IPLUGIN mode the application additionally links the isolated-plugin host support
(`DistImgui::dist_imgui_loader`, `DistImgui::dist_imgui_host_services`,
`DistImgui::dist_imgui_widget_tunnel`, `DistImgui::dist_imgui_abi`), which is provided by the
installed package when `IPLUGIN_SUPPORT=ON`.

The public header includes `imgui.h` because the API takes Dear ImGui types and flags.

### 1.2 Initialising the plugin

STATIC and SHARED need no plugin loading:

```cpp
#include "distimgui_colortextedit/colortextedit.hpp"

if (!ImGuiColorTextEdit::Available() || !ImGuiColorTextEdit::Initialize()) { /* cannot happen in direct modes */ }

int editor = ImGuiColorTextEdit::CreateEditor();
ImGuiColorTextEdit::SetText(editor, "int main() { return 0; }\n");
// each frame, inside an open host window:
ImGuiColorTextEdit::ShowEditor(editor, "source");
ImGuiColorTextEdit::DestroyEditor(editor);

ImGuiColorTextEdit::Shutdown();
```

`Available()` returns true in STATIC/SHARED. `Initialize()` registers the `colortextedit` tunnel
table idempotently (using the host services instance) and returns true, so Lua or other tunnel
clients can still dispatch calls in direct builds. In IPLUGIN, `Available()` checks whether the
module is loaded and `Initialize()` returns `Available()`; the plugin is loaded with the standard
distimgui loader and receives the host services table (declared range 5..5, UI tunnel v6),
registering its widget table under `colortextedit`:

```cpp
#include "distimgui_colortextedit/colortextedit.hpp"

#include "imgui.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"

distimgui_plugin_handle* plugin = distimgui_loader_plugin_open("libdistimgui_colortextedit_iplugin.dll");
if (plugin == nullptr) { /* distimgui_loader_error() */ }
const char* reason = nullptr;
if (distimgui_loader_plugin_init(plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK) {
    /* reason */
}
if (ImGuiColorTextEdit::Available() && ImGuiColorTextEdit::Initialize()) {
    /* use the API */
}
distimgui_loader_plugin_shutdown(plugin);
distimgui_loader_plugin_close(plugin);
```

### 1.3 How the header functions behave

In `STATIC`/`SHARED`, every function in `namespace ImGuiColorTextEdit` calls the linked upstream
`TextEditor` class directly (editor handles are integers to real `TextEditor` instances); no
`distimgui_arg` or tunnel invocation is used. In `IPLUGIN`, every function is a small inline
wrapper around one distimgui widget tunnel call:

```cpp
// inside colortextedit.hpp (excerpt)
inline bool IsEmpty(int editor)
{
    distimgui::client::Call call("colortextedit", "IsEmpty");
    call.i(&editor);
    int empty = 0;
    return call.exec(&empty) == DISTIMGUI_CALL_OK && empty != 0;
}
```

Consequences for the host code:

- in IPLUGIN the functions work while the plugin is loaded and initialised (the loader installs the
  tunnel backend used by `distimgui::client::Call`); direct modes work as soon as the linked
  library is present;
- in `STATIC`/`SHARED` the original upstream API is available by including `TextEditor.h` (or
  `ImGuiColorTextEdit/TextEditor.h`); the plugin target propagates both include directories. It is
  the same compiled `TextEditor` implementation linked by the wrapper;
- arguments are passed by value (`int`, `float`, `ImVec2`, flags as `int`, `const char*` strings
  are copied by the tunnel);
- output strings (`GetText`, `GetLineText`, `GetSectionText`, `GetLanguageNames`,
  `GetLanguageName`) are copied into a host-owned `std::string`; the header helper uses a 1024-byte
  stack buffer and retries with a heap buffer when the result is longer;
- an editor is an **opaque integer handle** `>= 1`; `0` means "no editor". When a handle is invalid
  or the call fails, a wrapper returns `0`, `false`, `0.0f`, an empty string or does nothing;
- `ShowEditor` must be called from the host's Dear ImGui frame, inside an open host window. It
  executes the editor's input and draw calls on the host's context and current window;
- text, cursor, scroll and configuration calls do not draw anything and may be called between
  frames; `SetCursor`, `ScrollToLine` and `SetFocus` take effect on the next `ShowEditor` (the editor
  can only compute layout while rendering);
- all functions are single-threaded UI calls: call them from the same thread as the Dear ImGui
  frame.

### 1.4 Font requirement: monospace

The upstream editor lays text out on a fixed character grid. It measures the cell width once as
`CalcTextSize("#").x` and draws every glyph at `column * glyphSize.x` with `ImFont::RenderChar`;
the per-glyph `AdvanceX` is not used for placement. Use a **monospace** font for the editor
(Roboto Mono, JetBrains Mono, Hack, Cousine, DejaVu Sans Mono, Inconsolata, ...).

With a proportional font such as Roboto, narrow glyphs float inside oversized cells, wide glyphs
overlap their neighbours, and caret/mouse mapping drifts from the rendered glyphs. This is the
upstream fixed-cell design, not a plugin, tunnel or distimgui defect, and it behaves the same in
`STATIC`, `SHARED` and `IPLUGIN` modes.

FreeType and stb_truetype also produce slightly different metrics for the same font: FreeType uses
hinted advances and integer `bitmap_left`, while stb_truetype keeps fractional advances and
subpixel/oversampled glyph offsets. The `#` cell width and each glyph's left bearing (`X0`) can
therefore differ between the two rasterizers. This is harmless with a monospace font, but with a
proportional font it changes how far each glyph is shifted inside its fixed cell. FreeType's
`NoHinting`/`LightHinting` loader flags can reduce the metric difference, but they do not make a
proportional font suitable for the grid.

### 1.5 Calling the plugin through the broker

The header functions target the in-process tunnel registry. When the plugin runs inside
`distimgui_broker.exe`, call the same tunnel module with `distimgui_broker_call()` and
`distimgui_arg` descriptors instead:

```cpp
#include "host/distimgui_broker.h"

distimgui_broker* broker = distimgui_broker_start(broker_exe, plugin_dll, &caps, &reason);

int32_t editor = 0;
distimgui_broker_call(broker, "colortextedit", "CreateEditor", nullptr, 0, &editor);

const char* source = "int answer = 42;\n";
int32_t handle = editor;
distimgui_arg set_args[2] = {};
set_args[0].kind = DISTIMGUI_ARG_INT;
set_args[0].value = &handle;
set_args[1].kind = DISTIMGUI_ARG_STR;
set_args[1].value = const_cast<char*>(source);
distimgui_broker_call(broker, "colortextedit", "SetText", set_args, 2);

// in a host frame: ShowEditor(handle, "##editor", size, child_flags, window_flags)
float size[2] = {0.0f, 0.0f};
int32_t child_flags = 0;
int32_t window_flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar;
const char* title = "##editor";
distimgui_arg show_args[5] = {};
show_args[0].kind = DISTIMGUI_ARG_INT;
show_args[0].value = &handle;
show_args[1].kind = DISTIMGUI_ARG_STR;
show_args[1].value = const_cast<char*>(title);
show_args[2].kind = DISTIMGUI_ARG_VEC2;
show_args[2].value = size;
show_args[3].kind = DISTIMGUI_ARG_INT;
show_args[3].value = &child_flags;
show_args[4].kind = DISTIMGUI_ARG_INT;
show_args[4].value = &window_flags;
int32_t changed = 0;
distimgui_broker_call(broker, "colortextedit", "ShowEditor", show_args, 5, &changed);

distimgui_broker_call(broker, "colortextedit", "DestroyEditor", &set_args[0], 1);
distimgui_broker_stop(broker);
```

For hosts that work without the plugin header, distimgui also ships the header-only C++17/20 helper
`sdk/distimgui_broker_client.hpp` (`distimgui::broker::Session` and `distimgui::broker::Call`),
which builds the argument list and handles statuses without raw `distimgui_arg` arrays:

```cpp
#include "sdk/distimgui_broker_client.hpp"

distimgui::broker::Session session = distimgui::broker::Session::start_widget(broker_exe, plugin_dll, &caps, &reason);
int32_t editor = 0;
auto create = session.call("colortextedit", "CreateEditor");
if (create.exec() == 0)
    editor = create.result();
session.call("colortextedit", "SetText", editor, "int answer = 42;\n").exec();
session.call("colortextedit", "DestroyEditor", editor).exec();
```

Note: broker CALL arguments are limited: `STR` arguments to 127 bytes, and `BUF` output arguments
are not written back by the broker channel (so the string-returning functions `GetText`,
`GetLineText`, `GetSectionText`, `GetLanguageNames`, `GetLanguageName` return empty strings over
the raw broker call). Scalar getters and all non-string functions work over the broker. This
repository's tests run the plugin in-process; broker execution is provided by distimgui.

## 2. How the tunnel is organised (IPLUGIN)

In `STATIC`/`SHARED` modes the header functions call the linked upstream `TextEditor` directly; this
section and the tunnel notes describe the `IPLUGIN` path.

- **No Dear ImGui source in the plugin.** `third_party/ImGuiColorTextEdit/TextEditor.cpp` is
  compiled unmodified against the host's Dear ImGui headers for types and enums only.
  `src/imgui_tunnel_shim.cpp` defines the `ImGui::` functions, `ImDrawList` methods, global
  `GImGui` context pointer and fake `ImGuiContext` / `ImGuiWindow` / `ImGuiIO` / `ImGuiStyle` /
  `ImFont` storage that the upstream code references, and forwards every operation to
  `distimgui_host_services::ui` (`distimgui_ui_tunnel`, version 6).
- **One frame snapshot per `ShowEditor`.** `ShowEditor` brackets `TextEditor::Render()` with
  `ImGuiTunnel_BeginFrame()` / `ImGuiTunnel_EndFrame()`: the shim copies the host frame state
  (`get_frame_state`: IO fields, style, font metrics, window geometry, clip rect, queued UTF-8
  text) and the full host style (`get_style`), refreshes the fake current/hovered window after
  child windows, popups and tooltips, and finally reports `io.WantCaptureMouse` back to the host.
- **Everything is executed on the host's context.** Child windows, popups, tooltips, buttons,
  `InputText` (host-owned buffer: `input_text` / `input_text_result` / `input_text_clear`),
  layout/window setup, keyboard and mouse queries, style/color/ID stacks, `CalcTextSize`, and the
  draw-list primitives (`draw_rect*`, `draw_line`, `draw_circle*`, `draw_triangle`, `draw_text`,
  `draw_glyph`, clip rects, channels) all run inside the host's Dear ImGui frame on the host's
  current window, using the host's font, layout and clipping.
- **Clipboard** goes through the host services (`io_get_clipboard` / `io_set_clipboard`).
- **Widget tunnel adapters.** `src/plugin.cpp` registers the module `colortextedit` with typed
  adapters; handles are indices into a vector of `EditorInstance*`. Output strings are written into
  caller buffers (`BUF` arguments); integers are passed by value; the `ReadString` helper in the
  header handles arbitrary lengths.
- **Broker.** The same plugin can run in `distimgui_broker.exe`: the broker provides its own
  `distimgui_ui_tunnel` table whose calls are serialized as `UI_CALL` / `UI_REPLY` messages in the
  shared memory block and executed by the host broker client on its own ImGui context; clipboard
  and textures use the broker `INTERACT` channel. The plugin's import table contains no `imgui` or
  `dist_imgui` DLL and it exports only `distimgui_plugin_export_v1`.

## 3. API reference

All functions are in `namespace ImGuiColorTextEdit` and declared in
`include/distimgui_colortextedit/colortextedit.hpp`. The examples assume:

```cpp
int editor = ImGuiColorTextEdit::CreateEditor();  // >= 1 after plugin init
```

### 3.1 Module and lifecycle

#### `const char* Module()`
Returns the tunnel module name `"colortextedit"` (used with the raw tunnel/broker API).

```cpp
const char* module = ImGuiColorTextEdit::Module();  // "colortextedit"
```

#### `int CreateEditor()`
Creates an editor inside the plugin and returns its handle (`>= 1`), or `0` when the plugin is not
initialised / refuses.

```cpp
int editor = ImGuiColorTextEdit::CreateEditor();
if (editor == 0)
{
    std::fprintf(stderr, "CreateEditor failed\n");
}
```

#### `void DestroyEditor(int editor)`
Destroys the editor and releases its memory. The handle becomes invalid; destroying `0` or an
already destroyed handle is a no-op.

```cpp
ImGuiColorTextEdit::DestroyEditor(editor);
editor = 0;
```

### 3.2 Display

#### `bool ShowEditor(int editor, const char* title = "##editor", const ImVec2& size = ImVec2(0, 0), ImGuiChildFlags child_flags = ImGuiChildFlags_None, ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar)`
Shows the editor in the current host window at the current cursor position (like a child window
with the editor inside). `size` `(0, 0)` fills the remaining content region of the host window.
`title` is the child window id/title; `window_flags` defaults to no-move plus horizontal scrollbar.
Returns `true` when the document changed during this frame (typing, paste, undo, cut, ...).

```cpp
// Inside ImGui::Begin("Editor") ... ImGui::End():
const bool changed = ImGuiColorTextEdit::ShowEditor(editor, "source", ImVec2(0.0f, -30.0f));
if (changed)
{
    std::string text = ImGuiColorTextEdit::GetText(editor);
    // use the updated document
}

// All arguments explicitly:
const bool changed_full = ImGuiColorTextEdit::ShowEditor(
    editor, "##source", ImVec2(600.0f, 400.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar);
```

#### `void SetFocus(int editor)`
Requests keyboard focus for the editor on the next `ShowEditor`.

```cpp
ImGuiColorTextEdit::SetFocus(editor);
```

### 3.3 Text

#### `void SetText(int editor, const char* utf8)`
Replaces the whole document with UTF-8 text. It resets the editor state and does not create undo
history; it still bumps the change counter. `nullptr` is treated as an empty string.

```cpp
ImGuiColorTextEdit::SetText(editor, "int main()\n{\n    return 0;\n}\n");
```

#### `std::string GetText(int editor)`
Returns the whole document as UTF-8. Returns an empty string on an invalid handle.

```cpp
std::string text = ImGuiColorTextEdit::GetText(editor);
std::printf("%zu bytes\n", text.size());
```

#### `bool IsEmpty(int editor)`
Returns `true` when the document is empty.

```cpp
bool empty = ImGuiColorTextEdit::IsEmpty(editor);
```

#### `int GetLineCount(int editor)`
Returns the number of lines in the document (0 on failure).

```cpp
int lines = ImGuiColorTextEdit::GetLineCount(editor);
```

#### `std::string GetLineText(int editor, int line)`
Returns the text of one 0-based line without the line terminator (empty on failure).

```cpp
std::string line2 = ImGuiColorTextEdit::GetLineText(editor, 2);
```

#### `std::string GetSectionText(int editor, int start_line, int start_index, int end_line, int end_index)`
Returns the text between two document positions `(line, byte index)` — `start` inclusive, `end`
exclusive.

```cpp
// "#include" from line 0, index 0 to line 0, index 8:
std::string section = ImGuiColorTextEdit::GetSectionText(editor, 0, 0, 0, 8);
```

### 3.4 Language

#### `std::vector<std::string> GetLanguageNames()`
Returns the names of the languages compiled into the plugin (e.g. `"C"`, `"C++"`, `"Python"`,
`"Lua"`, ...). The tunnel sends them newline-separated; the header splits them.

```cpp
std::vector<std::string> languages = ImGuiColorTextEdit::GetLanguageNames();
for (const std::string& name : languages)
{
    std::printf("language: %s\n", name.c_str());
}
```

#### `bool SetLanguage(int editor, const char* name)`
Selects a language by name; returns `true` when found. `""` clears the language. An unknown name
returns `false` and keeps the current language.

```cpp
bool ok = ImGuiColorTextEdit::SetLanguage(editor, "C++");
bool cleared = ImGuiColorTextEdit::SetLanguage(editor, "");  // no highlighting
```

#### `bool SetLanguageByExtension(int editor, const char* extension)`
Selects a language by file extension (e.g. `"cpp"`, `".py"`, `"lua"`); returns `true` when found.

```cpp
bool ok = ImGuiColorTextEdit::SetLanguageByExtension(editor, "cpp");
```

#### `std::string GetLanguageName(int editor)`
Returns the name of the editor's current language (empty when none is selected).

```cpp
std::string current = ImGuiColorTextEdit::GetLanguageName(editor);
```

### 3.5 Palette

Palette indices are the upstream `TextEditor::Color` enum values: `0` text, `1` keyword,
`2` declaration, `3` number, `4` string, `5` punctuation, `6` preprocessor, `7` identifier,
`8` qualified separator, `9` comment, `10` background, `11` cursor, `12` selection,
`13` whitespace, `14` matching bracket background, `15` matching bracket active,
`16..18` matching bracket levels, `19` matching bracket error, `20` line number,
`21` current line number, `22` current line highlight, `23` current line highlight border,
`24` section, `25..33` custom colours 1..9. Colours are `0xRRGGBBAA` (`ImU32`).

#### `int GetPaletteColorCount()`
Returns the number of palette entries (`34` in the current upstream revision).

```cpp
int palette_count = ImGuiColorTextEdit::GetPaletteColorCount();
```

#### `void SetDarkPalette(int editor)`
Applies the upstream dark palette.

```cpp
ImGuiColorTextEdit::SetDarkPalette(editor);
```

#### `void SetLightPalette(int editor)`
Applies the upstream light palette.

```cpp
ImGuiColorTextEdit::SetLightPalette(editor);
```

#### `void SetPaletteColor(int editor, int color_index, std::uint32_t color)`
Overrides one palette entry (`color_index` is a `TextEditor::Color` index, `color` is
`0xRRGGBBAA`).

```cpp
ImGuiColorTextEdit::SetPaletteColor(editor, 10, 0x1E1E1EFFu);  // background
```

#### `std::uint32_t GetPaletteColor(int editor, int color_index)`
Reads one palette entry as `0xRRGGBBAA` (0 on failure).

```cpp
std::uint32_t background = ImGuiColorTextEdit::GetPaletteColor(editor, 10);
```

### 3.6 Boolean configuration

Each option has a `Set...` function taking `bool` and a getter returning `bool`:

```cpp
ImGuiColorTextEdit::SetInsertSpacesOnTabs(editor, true);
bool insert_spaces = ImGuiColorTextEdit::IsInsertSpacesOnTabs(editor);

ImGuiColorTextEdit::SetWordWrapEnabled(editor, true);
bool word_wrap = ImGuiColorTextEdit::IsWordWrapEnabled(editor);

ImGuiColorTextEdit::SetReadOnlyEnabled(editor, false);
bool read_only = ImGuiColorTextEdit::IsReadOnlyEnabled(editor);

ImGuiColorTextEdit::SetCaretsVisible(editor, true);
bool carets = ImGuiColorTextEdit::IsCaretsVisible(editor);

ImGuiColorTextEdit::SetAutoIndentEnabled(editor, true);
bool auto_indent = ImGuiColorTextEdit::IsAutoIndentEnabled(editor);

ImGuiColorTextEdit::SetShowWhitespacesEnabled(editor, true);
bool show_whitespaces = ImGuiColorTextEdit::IsShowWhitespacesEnabled(editor);

ImGuiColorTextEdit::SetShowLineNumbersEnabled(editor, true);
bool line_numbers = ImGuiColorTextEdit::IsShowLineNumbersEnabled(editor);

ImGuiColorTextEdit::SetShowMiniMapEnabled(editor, true);
bool minimap = ImGuiColorTextEdit::IsShowMiniMapEnabled(editor);

ImGuiColorTextEdit::SetShowCurrentLineHighlightEnabled(editor, true);
bool current_line = ImGuiColorTextEdit::IsShowCurrentLineHighlightEnabled(editor);

ImGuiColorTextEdit::SetShowMatchingBrackets(editor, true);
bool matching_brackets = ImGuiColorTextEdit::IsShowingMatchingBrackets(editor);

ImGuiColorTextEdit::SetShowCodeBlockLines(editor, true);
bool code_blocks = ImGuiColorTextEdit::IsShowingCodeBlockLines(editor);

ImGuiColorTextEdit::SetCompletePairedGlyphs(editor, true);
bool paired_glyphs = ImGuiColorTextEdit::IsCompletingPairedGlyphs(editor);

ImGuiColorTextEdit::SetLineFoldingEnabled(editor, true);
bool folding = ImGuiColorTextEdit::IsLineFoldingEnabled(editor);

ImGuiColorTextEdit::SetOverwriteEnabled(editor, false);
bool overwrite = ImGuiColorTextEdit::IsOverwriteEnabled(editor);

ImGuiColorTextEdit::SetSmoothScrollingEnabled(editor, true);
bool smooth = ImGuiColorTextEdit::IsSmoothScrollingEnabled(editor);
```

| Setter | Getter | Meaning |
|---|---|---|
| `SetInsertSpacesOnTabs` | `IsInsertSpacesOnTabs` | Tab inserts spaces |
| `SetWordWrapEnabled` | `IsWordWrapEnabled` | Soft word wrap |
| `SetReadOnlyEnabled` | `IsReadOnlyEnabled` | Read-only mode |
| `SetCaretsVisible` | `IsCaretsVisible` | Draw the caret |
| `SetAutoIndentEnabled` | `IsAutoIndentEnabled` | Keep indentation on new lines |
| `SetShowWhitespacesEnabled` | `IsShowWhitespacesEnabled` | Show whitespace glyphs |
| `SetShowLineNumbersEnabled` | `IsShowLineNumbersEnabled` | Line number gutter |
| `SetShowMiniMapEnabled` | `IsShowMiniMapEnabled` | Minimap |
| `SetShowCurrentLineHighlightEnabled` | `IsShowCurrentLineHighlightEnabled` | Highlight current line |
| `SetShowMatchingBrackets` | `IsShowingMatchingBrackets` | Highlight matching brackets |
| `SetShowCodeBlockLines` | `IsShowingCodeBlockLines` | Background lines for code blocks |
| `SetCompletePairedGlyphs` | `IsCompletingPairedGlyphs` | Auto-close `()`, `[]`, `{}`, quotes |
| `SetLineFoldingEnabled` | `IsLineFoldingEnabled` | Code folding |
| `SetOverwriteEnabled` | `IsOverwriteEnabled` | Overwrite mode |
| `SetSmoothScrollingEnabled` | `IsSmoothScrollingEnabled` | Smooth scroll animation |

### 3.7 Metrics

#### `void SetTabSize(int editor, int value)` / `int GetTabSize(int editor)`
Sets / reads the tab width in spaces.

```cpp
ImGuiColorTextEdit::SetTabSize(editor, 4);
int tab_size = ImGuiColorTextEdit::GetTabSize(editor);
```

#### `void SetLineSpacing(int editor, float value)` / `float GetLineSpacing(int editor)`
Sets / reads the line spacing multiplier (1.0 is the default height).

```cpp
ImGuiColorTextEdit::SetLineSpacing(editor, 1.25f);
float spacing = ImGuiColorTextEdit::GetLineSpacing(editor);
```

### 3.8 Editing

#### `bool CanUndo(int editor)` / `bool CanRedo(int editor)`
Whether an undo / redo step is available.

```cpp
bool can_undo = ImGuiColorTextEdit::CanUndo(editor);
bool can_redo = ImGuiColorTextEdit::CanRedo(editor);
```

#### `void Undo(int editor)` / `void Redo(int editor)`
Undoes / redoes the last transaction.

```cpp
ImGuiColorTextEdit::Undo(editor);
ImGuiColorTextEdit::Redo(editor);
```

#### `void Cut(int editor)` / `void Copy(int editor)` / `void Paste(int editor)`
Cut the selection to the host clipboard, copy the selection to the host clipboard, or paste from
the host clipboard.

```cpp
ImGuiColorTextEdit::Cut(editor);
ImGuiColorTextEdit::Copy(editor);
ImGuiColorTextEdit::Paste(editor);
```

#### `void SelectAll(int editor)`
Selects the whole document.

```cpp
ImGuiColorTextEdit::SelectAll(editor);
```

#### `void ClearCursors(int editor)`
Removes all secondary cursors and selections, leaving only the main cursor.

```cpp
ImGuiColorTextEdit::ClearCursors(editor);
```

#### `void SetCursor(int editor, int line, int index)`
Sets the main cursor to the 0-based `(line, byte index)` position. Takes effect on the next
`ShowEditor`.

```cpp
ImGuiColorTextEdit::SetCursor(editor, 2, 4);
```

#### `void GetCursorPosition(int editor, int* line, int* index)`
Reads the current cursor position into caller variables. `nullptr` is allowed for either output.

```cpp
int cursor_line = 0;
int cursor_index = 0;
ImGuiColorTextEdit::GetCursorPosition(editor, &cursor_line, &cursor_index);
std::printf("cursor: %d:%d\n", cursor_line, cursor_index);
```

#### `void ScrollToLine(int editor, int line, int alignment = 1)`
Scrolls the editor to a line. `alignment`: `0` = top, `1` = middle (default), `2` = bottom. Takes
effect on the next `ShowEditor`.

```cpp
ImGuiColorTextEdit::ScrollToLine(editor, 10);        // middle
ImGuiColorTextEdit::ScrollToLine(editor, 0, 0);      // top
```

### 3.9 Markers and squiggles

#### `void AddMarker(int editor, int line, std::uint32_t line_color, std::uint32_t text_color, const char* line_tooltip, const char* text_tooltip)`
Adds a marker to a line: `line_color` colours the line-number gutter, `text_color` the line text;
both tooltips are UTF-8 and may be `""`/`nullptr`.

```cpp
ImGuiColorTextEdit::AddMarker(editor, 2, 0xFFFFFFFFu, 0x40FF40FFu, "line marker", "text marker");
```

#### `void ClearMarkers(int editor)`
Removes all markers.

```cpp
ImGuiColorTextEdit::ClearMarkers(editor);
```

#### `void AddSquiggle(int editor, int start_line, int start_index, int end_line, int end_index, int type, std::uint32_t color, const char* tooltip = "", int style = 0)`
Adds a squiggle over a text range (`type` is an application-defined squiggle type id, `color` is
`0xRRGGBBAA`, `tooltip` is UTF-8; `style` `0` = wave, `1` = background).

```cpp
ImGuiColorTextEdit::AddSquiggle(editor, 2, 4, 2, 8, 1, 0xFF4040FFu, "unknown identifier", 0);
ImGuiColorTextEdit::AddSquiggle(editor, 3, 0, 3, 5, 2, 0xFFFF0040u, "search match", 1);
```

#### `void ClearSquiggles(int editor)`
Removes all squiggles.

```cpp
ImGuiColorTextEdit::ClearSquiggles(editor);
```

### 3.10 Change tracking

#### `int GetChangeCount(int editor)`
Monotonic counter of document changes: incremented by the plugin's internal change callback
(typing, paste, undo, redo, cut, ...) and by each `SetText`. Callbacks cannot cross the C ABI, so
the host polls this counter instead of registering a change callback.

```cpp
int previous = ImGuiColorTextEdit::GetChangeCount(editor);
// ... later, e.g. after ShowEditor:
const int current = ImGuiColorTextEdit::GetChangeCount(editor);
if (current != previous)
{
    previous = current;
    std::string saved = ImGuiColorTextEdit::GetText(editor);
}
```

## 4. Complete host skeleton (IPLUGIN)

For STATIC/SHARED, omit the loader steps and call the same API directly after `Initialize()`.

```cpp
#include "distimgui_colortextedit/colortextedit.hpp"

#include "imgui.h"
#include "dist/distimgui_renderer_null.h"  // or a display module header
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"

int g_editor = 0;
distimgui_plugin_handle* g_plugin = nullptr;

void HostUi()
{
    ImGui::SetNextWindowSize(ImVec2(900.0f, 620.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Editor");

    if (ImGui::Button("Undo"))
        ImGuiColorTextEdit::Undo(g_editor);
    ImGui::SameLine();
    if (ImGui::Button("Redo"))
        ImGuiColorTextEdit::Redo(g_editor);
    ImGui::SameLine();
    if (ImGui::Button("Copy"))
        ImGuiColorTextEdit::Copy(g_editor);
    ImGui::SameLine();
    if (ImGui::Button("Paste"))
        ImGuiColorTextEdit::Paste(g_editor);

    // ShowEditor fills the rest of the window, leaving 30 px for a status line.
    if (ImGuiColorTextEdit::ShowEditor(g_editor, "source", ImVec2(0.0f, -30.0f)))
    {
        // document changed this frame
    }
    ImGui::Text("lines: %d, changes: %d", ImGuiColorTextEdit::GetLineCount(g_editor),
                ImGuiColorTextEdit::GetChangeCount(g_editor));
    ImGui::End();
}

int main(int argc, char** argv)
{
    const char* plugin_path = argc > 1 ? argv[1] : "libdistimgui_colortextedit_iplugin.dll";

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 800.0f);
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::GetIO().Fonts->AddFontDefault();
    distimgui_null_init();

    distimgui_render_caps caps = {};
    distimgui_renderer_caps(&caps);
    distimgui_host_services_set_render_caps(&caps);

    g_plugin = distimgui_loader_plugin_open(plugin_path);
    if (g_plugin == nullptr)
        return 1;
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(g_plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
        return 2;

    g_editor = ImGuiColorTextEdit::CreateEditor();
    ImGuiColorTextEdit::SetLanguage(g_editor, "C++");
    ImGuiColorTextEdit::SetText(g_editor, "int main()\n{\n    return 0;\n}\n");
    ImGuiColorTextEdit::SetDarkPalette(g_editor);
    ImGuiColorTextEdit::SetShowLineNumbersEnabled(g_editor, true);

    for (int frame = 0; frame < 3; frame++)
    {
        distimgui_null_new_frame();
        ImGui::NewFrame();
        HostUi();
        ImGui::Render();
        distimgui_null_render_draw_data(ImGui::GetDrawData());
        distimgui_host_services_poll();
    }

    ImGuiColorTextEdit::DestroyEditor(g_editor);
    distimgui_loader_plugin_shutdown(g_plugin);
    distimgui_loader_plugin_close(g_plugin);
    distimgui_null_shutdown();
    ImGui::DestroyContext();
    return 0;
}
```

With a display module the loop is `distimgui_display_run(display, ui_callback, user)` instead of
the manual `NewFrame`/`Render` sequence; see `examples/editor_demo/main.cpp`.

## 5. Limits and notes

- **Callbacks not exposed.** Upstream callbacks that receive editor internals (custom caret and
  line-number renderers, decorators, context menus, autocomplete providers, transaction callbacks,
  language registration) do not cross the C ABI. `GetChangeCount` replaces the change callback.
- **One focused editor per frame.** All editors share one fake `ImGuiIO` snapshot; two visible
  editors in the same host frame would both consume the same queued text characters.
- **Platform IME data** written by the upstream code is captured in the shim's fake context and is
  not forwarded to the host IME.
- **Headers must match.** The plugin compiles against the host's installed Dear ImGui headers; the
  host and plugin must use the same Dear ImGui version.
- **Broker messages.** In broker mode `STR` arguments of plugin calls are limited to 127 bytes and
  `BUF` output strings are not written back by the broker CALL channel; the editor's own text is not
  limited when it stays inside the plugin (typing, `GetText` in-process), only the `SetText` call
  arguments sent through the broker are.


## 6. Runner, screenshots and calling without this header

- `distimgui::Runner` (the distimgui SDK header `sdk/distimgui_runner.hpp`) creates the window,
  loads/unloads this plugin DLL (`LoadPlugin`/`UnloadPlugin`), switches visual backends
  (`RequestBackend`) and font rasterizers (`RequestFontDriver`), runs the frame loop
  (`Run` or `BeginFrame`/`EndFrame`) and saves BMP/RGBA screenshots
  (`RequestScreenshot`/`LastScreenshot`).
- Without including this header, the host can call the plugin through the widget tunnel module
  `colortextedit` using `distimgui::client::Call` (SDK header `sdk/distimgui_client.hpp`) and
  discover function signatures from the manifest using `distimgui::manifest::Document`
  (`sdk/distimgui_manifest.hpp`).
- In IPLUGIN mode the plugin's upstream `ImGui::` calls are implemented by
  `src/imgui_tunnel_shim.cpp`; it snapshots the host frame state and mirrors layout state read by
  upstream code (for example `ImGuiWindow::DC.IsSameLine`), so direct (STATIC/SHARED) and isolated
  rendering match.
