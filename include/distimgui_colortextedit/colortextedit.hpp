#pragma once

/**
 * ImGuiColorTextEdit as a distimgui isolated widget plugin.
 *
 * The plugin embeds the unmodified sources of https://github.com/goossens/ImGuiColorTextEdit;
 * they are compiled against the host's Dear ImGui headers for types and enums only and every Dear
 * ImGui call goes through the host UI tunnel (host services version 5, UI tunnel version 4). No
 * Dear ImGui source is compiled into the plugin.
 *
 * This header is the host-side abstraction layer: it turns the editor's classes (TextEditor,
 * Language, Palette, document, cursors, ...) into free functions that look like Dear ImGui calls
 * and are called through the distimgui widget tunnel. No class, container or allocation ever
 * leaves the plugin: an editor is an opaque integer handle, configuration is passed by value and
 * strings are copied into a caller buffer. All memory stays inside the plugin.
 *
 *     int editor = ImGuiColorTextEdit::CreateEditor();
 *     ImGuiColorTextEdit::SetLanguage(editor, "C++");
 *     ImGuiColorTextEdit::SetText(editor, "int main() { return 0; }\n");
 *     // in your frame, inside a host window:
 *     ImGuiColorTextEdit::ShowEditor(editor, "source");
 *
 * Requires distimgui host services v5 (with the UI tunnel) and the plugin loaded through
 * dist_imgui_loader: its tunnel module is "colortextedit".
 */

#include "imgui.h"

#include "sdk/distimgui_client.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ImGuiColorTextEdit
{
/** Tunnel module name registered by the plugin. */
inline const char* Module()
{
    return "colortextedit";
}

namespace detail
{
// String-returning calls: the plugin writes into a stack buffer and returns the full length, so
// the helper retries once with a buffer of that size. Integer arguments live in a vector in the
// same scope as exec(): the call stores pointers to them until it is executed.
inline std::string ReadString(const char* function, const int* args, int arg_count)
{
    char stack_buffer[1024];
    char* buffer = stack_buffer;
    std::uint32_t capacity = static_cast<std::uint32_t>(sizeof(stack_buffer));
    std::vector<char> heap_buffer;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        std::vector<int> storage(args, args + arg_count);
        distimgui::client::Call call("colortextedit", function);
        for (int i = 0; i < arg_count; ++i)
        {
            call.i(&storage[static_cast<std::size_t>(i)]);
        }
        call.buf(buffer, capacity);
        int length = 0;
        if (call.exec(&length) != DISTIMGUI_CALL_OK || length < 0)
        {
            return std::string();
        }
        if (length < static_cast<int>(capacity))
        {
            return std::string(buffer, static_cast<std::size_t>(length));
        }
        heap_buffer.assign(static_cast<std::size_t>(length) + 1u, '\0');
        buffer = heap_buffer.data();
        capacity = static_cast<std::uint32_t>(heap_buffer.size());
    }
    return std::string();
}
}  // namespace detail

/* ------------------------------------------------------------------ lifecycle */

/** Creates an editor inside the plugin. Returns its handle (>= 1), or 0 when the plugin refuses. */
inline int CreateEditor()
{
    distimgui::client::Call call("colortextedit", "CreateEditor");
    int editor = 0;
    return call.exec(&editor) == DISTIMGUI_CALL_OK ? editor : 0;
}

inline void DestroyEditor(int editor)
{
    distimgui::client::Call call("colortextedit", "DestroyEditor");
    call.i(&editor);
    call.exec();
}

/* ------------------------------------------------------------------ display */

/** Shows the editor in the current host window at the cursor position, like any Dear ImGui widget.
 * size (0, 0) fills the host's remaining content region. Returns true when the document changed
 * during this frame (typing, paste, undo, cut, ...). */
inline bool ShowEditor(int editor,
                       const char* title = "##editor",
                       const ImVec2& size = ImVec2(0.0f, 0.0f),
                       ImGuiChildFlags child_flags = ImGuiChildFlags_None,
                       ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar)
{
    float size_xy[2] = {size.x, size.y};
    int child = static_cast<int>(child_flags);
    int window = static_cast<int>(window_flags);
    distimgui::client::Call call("colortextedit", "ShowEditor");
    call.i(&editor).str(title != nullptr ? title : "##editor").v2(size_xy).i(&child).i(&window);
    int changed = 0;
    return call.exec(&changed) == DISTIMGUI_CALL_OK && changed != 0;
}

/** Gives keyboard focus to the editor on the next ShowEditor. */
inline void SetFocus(int editor)
{
    distimgui::client::Call call("colortextedit", "SetFocus");
    call.i(&editor);
    call.exec();
}

/* ------------------------------------------------------------------ text */

/** Replaces the whole document (UTF-8). Does not create undo history. */
inline void SetText(int editor, const char* utf8)
{
    distimgui::client::Call call("colortextedit", "SetText");
    call.i(&editor).str(utf8 != nullptr ? utf8 : "");
    call.exec();
}

inline std::string GetText(int editor)
{
    int args[] = {editor};
    return detail::ReadString("GetText", args, 1);
}

inline bool IsEmpty(int editor)
{
    distimgui::client::Call call("colortextedit", "IsEmpty");
    call.i(&editor);
    int empty = 0;
    return call.exec(&empty) == DISTIMGUI_CALL_OK && empty != 0;
}

inline int GetLineCount(int editor)
{
    distimgui::client::Call call("colortextedit", "GetLineCount");
    call.i(&editor);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline std::string GetLineText(int editor, int line)
{
    int args[] = {editor, line};
    return detail::ReadString("GetLineText", args, 2);
}

inline std::string GetSectionText(int editor, int start_line, int start_index, int end_line, int end_index)
{
    int args[] = {editor, start_line, start_index, end_line, end_index};
    return detail::ReadString("GetSectionText", args, 5);
}

/* ------------------------------------------------------------------ language */

/** Names of the languages compiled into the plugin ("C", "C++", "Python", ...). */
inline std::vector<std::string> GetLanguageNames()
{
    const std::string joined = detail::ReadString("GetLanguageNames", nullptr, 0);
    std::vector<std::string> names;
    std::size_t start = 0;
    while (start <= joined.size())
    {
        const std::size_t end = joined.find('\n', start);
        const std::size_t stop = end == std::string::npos ? joined.size() : end;
        if (stop > start)
        {
            names.push_back(joined.substr(start, stop - start));
        }
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return names;
}

/** Chooses a language by name ("C++", "Lua", "Python", ...) or clears it with "". */
inline bool SetLanguage(int editor, const char* name)
{
    distimgui::client::Call call("colortextedit", "SetLanguage");
    call.i(&editor).str(name != nullptr ? name : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool SetLanguageByExtension(int editor, const char* extension)
{
    distimgui::client::Call call("colortextedit", "SetLanguageByExtension");
    call.i(&editor).str(extension != nullptr ? extension : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline std::string GetLanguageName(int editor)
{
    int args[] = {editor};
    return detail::ReadString("GetLanguageName", args, 1);
}

/* ------------------------------------------------------------------ palette */

/** Number of palette entries (TextEditor::Color::count). */
inline int GetPaletteColorCount()
{
    distimgui::client::Call call("colortextedit", "GetPaletteColorCount");
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline void SetDarkPalette(int editor)
{
    distimgui::client::Call call("colortextedit", "SetDarkPalette");
    call.i(&editor);
    call.exec();
}

inline void SetLightPalette(int editor)
{
    distimgui::client::Call call("colortextedit", "SetLightPalette");
    call.i(&editor);
    call.exec();
}

/** color is 0xRRGGBBAA like ImU32. color_index is TextEditor::Color. */
inline void SetPaletteColor(int editor, int color_index, std::uint32_t color)
{
    int packed = static_cast<int>(color);
    distimgui::client::Call call("colortextedit", "SetPaletteColor");
    call.i(&editor).i(&color_index).i(&packed);
    call.exec();
}

inline std::uint32_t GetPaletteColor(int editor, int color_index)
{
    distimgui::client::Call call("colortextedit", "GetPaletteColor");
    call.i(&editor).i(&color_index);
    int packed = 0;
    return call.exec(&packed) == DISTIMGUI_CALL_OK ? static_cast<std::uint32_t>(packed) : 0u;
}

/* ------------------------------------------------------------------ configuration */

#define IMGUICT_BOOL_ACCESSORS(Name, Setter, Getter, SetCall, GetCall) \
    inline void Setter(int editor, bool value)                         \
    {                                                                  \
        int flag = value ? 1 : 0;                                      \
        distimgui::client::Call call("colortextedit", SetCall);        \
        call.i(&editor).i(&flag);                                      \
        call.exec();                                                   \
    }                                                                  \
    inline bool Getter(int editor)                                     \
    {                                                                  \
        distimgui::client::Call call("colortextedit", GetCall);        \
        call.i(&editor);                                               \
        int flag = 0;                                                  \
        return call.exec(&flag) == DISTIMGUI_CALL_OK && flag != 0;     \
    }

IMGUICT_BOOL_ACCESSORS(InsertSpaces, SetInsertSpacesOnTabs, IsInsertSpacesOnTabs, "SetInsertSpacesOnTabs", "IsInsertSpacesOnTabs")
IMGUICT_BOOL_ACCESSORS(WordWrap, SetWordWrapEnabled, IsWordWrapEnabled, "SetWordWrapEnabled", "IsWordWrapEnabled")
IMGUICT_BOOL_ACCESSORS(ReadOnly, SetReadOnlyEnabled, IsReadOnlyEnabled, "SetReadOnlyEnabled", "IsReadOnlyEnabled")
IMGUICT_BOOL_ACCESSORS(Carets, SetCaretsVisible, IsCaretsVisible, "SetCaretsVisible", "IsCaretsVisible")
IMGUICT_BOOL_ACCESSORS(AutoIndent, SetAutoIndentEnabled, IsAutoIndentEnabled, "SetAutoIndentEnabled", "IsAutoIndentEnabled")
IMGUICT_BOOL_ACCESSORS(Whitespaces, SetShowWhitespacesEnabled, IsShowWhitespacesEnabled, "SetShowWhitespacesEnabled", "IsShowWhitespacesEnabled")
IMGUICT_BOOL_ACCESSORS(LineNumbers, SetShowLineNumbersEnabled, IsShowLineNumbersEnabled, "SetShowLineNumbersEnabled", "IsShowLineNumbersEnabled")
IMGUICT_BOOL_ACCESSORS(MiniMap, SetShowMiniMapEnabled, IsShowMiniMapEnabled, "SetShowMiniMapEnabled", "IsShowMiniMapEnabled")
IMGUICT_BOOL_ACCESSORS(CurrentLineHighlight,
                       SetShowCurrentLineHighlightEnabled,
                       IsShowCurrentLineHighlightEnabled,
                       "SetShowCurrentLineHighlightEnabled",
                       "IsShowCurrentLineHighlightEnabled")
IMGUICT_BOOL_ACCESSORS(MatchingBrackets, SetShowMatchingBrackets, IsShowingMatchingBrackets, "SetShowMatchingBrackets", "IsShowingMatchingBrackets")
IMGUICT_BOOL_ACCESSORS(CodeBlockLines, SetShowCodeBlockLines, IsShowingCodeBlockLines, "SetShowCodeBlockLines", "IsShowingCodeBlockLines")
IMGUICT_BOOL_ACCESSORS(CompletePairedGlyphs, SetCompletePairedGlyphs, IsCompletingPairedGlyphs, "SetCompletePairedGlyphs", "IsCompletingPairedGlyphs")
IMGUICT_BOOL_ACCESSORS(LineFolding, SetLineFoldingEnabled, IsLineFoldingEnabled, "SetLineFoldingEnabled", "IsLineFoldingEnabled")
IMGUICT_BOOL_ACCESSORS(Overwrite, SetOverwriteEnabled, IsOverwriteEnabled, "SetOverwriteEnabled", "IsOverwriteEnabled")
IMGUICT_BOOL_ACCESSORS(SmoothScrolling, SetSmoothScrollingEnabled, IsSmoothScrollingEnabled, "SetSmoothScrollingEnabled", "IsSmoothScrollingEnabled")

#undef IMGUICT_BOOL_ACCESSORS

inline void SetTabSize(int editor, int value)
{
    distimgui::client::Call call("colortextedit", "SetTabSize");
    call.i(&editor).i(&value);
    call.exec();
}

inline int GetTabSize(int editor)
{
    distimgui::client::Call call("colortextedit", "GetTabSize");
    call.i(&editor);
    int value = 0;
    return call.exec(&value) == DISTIMGUI_CALL_OK ? value : 0;
}

inline void SetLineSpacing(int editor, float value)
{
    distimgui::client::Call call("colortextedit", "SetLineSpacing");
    call.i(&editor).f(&value);
    call.exec();
}

inline float GetLineSpacing(int editor)
{
    float value = 0.0f;
    distimgui::client::Call call("colortextedit", "GetLineSpacing");
    call.i(&editor).f(&value);
    call.exec();
    return value;
}

/* ------------------------------------------------------------------ editing */

inline bool CanUndo(int editor)
{
    distimgui::client::Call call("colortextedit", "CanUndo");
    call.i(&editor);
    int value = 0;
    return call.exec(&value) == DISTIMGUI_CALL_OK && value != 0;
}

inline bool CanRedo(int editor)
{
    distimgui::client::Call call("colortextedit", "CanRedo");
    call.i(&editor);
    int value = 0;
    return call.exec(&value) == DISTIMGUI_CALL_OK && value != 0;
}

inline void Undo(int editor)
{
    distimgui::client::Call call("colortextedit", "Undo");
    call.i(&editor);
    call.exec();
}

inline void Redo(int editor)
{
    distimgui::client::Call call("colortextedit", "Redo");
    call.i(&editor);
    call.exec();
}

inline void Cut(int editor)
{
    distimgui::client::Call call("colortextedit", "Cut");
    call.i(&editor);
    call.exec();
}

inline void Copy(int editor)
{
    distimgui::client::Call call("colortextedit", "Copy");
    call.i(&editor);
    call.exec();
}

inline void Paste(int editor)
{
    distimgui::client::Call call("colortextedit", "Paste");
    call.i(&editor);
    call.exec();
}

inline void SelectAll(int editor)
{
    distimgui::client::Call call("colortextedit", "SelectAll");
    call.i(&editor);
    call.exec();
}

inline void ClearCursors(int editor)
{
    distimgui::client::Call call("colortextedit", "ClearCursors");
    call.i(&editor);
    call.exec();
}

inline void SetCursor(int editor, int line, int index)
{
    distimgui::client::Call call("colortextedit", "SetCursor");
    call.i(&editor).i(&line).i(&index);
    call.exec();
}

inline void GetCursorPosition(int editor, int* line, int* index)
{
    int fallback = 0;
    int* out_line = line != nullptr ? line : &fallback;
    int* out_index = index != nullptr ? index : &fallback;
    distimgui::client::Call call("colortextedit", "GetCursorPosition");
    call.i(&editor).i(out_line).i(out_index);
    call.exec();
}

/** alignment: 0 = top, 1 = middle, 2 = bottom (TextEditor::Scroll). */
inline void ScrollToLine(int editor, int line, int alignment = 1)
{
    distimgui::client::Call call("colortextedit", "ScrollToLine");
    call.i(&editor).i(&line).i(&alignment);
    call.exec();
}

/* ------------------------------------------------------------------ markers and squiggles */

inline void AddMarker(int editor, int line, std::uint32_t line_color, std::uint32_t text_color, const char* line_tooltip, const char* text_tooltip)
{
    int line_col = static_cast<int>(line_color);
    int text_col = static_cast<int>(text_color);
    distimgui::client::Call call("colortextedit", "AddMarker");
    call.i(&editor)
        .i(&line)
        .i(&line_col)
        .i(&text_col)
        .str(line_tooltip != nullptr ? line_tooltip : "")
        .str(text_tooltip != nullptr ? text_tooltip : "");
    call.exec();
}

inline void ClearMarkers(int editor)
{
    distimgui::client::Call call("colortextedit", "ClearMarkers");
    call.i(&editor);
    call.exec();
}

/** style: 0 = wave, 1 = background (TextEditor::SquiggleStyle). */
inline void AddSquiggle(
    int editor, int start_line, int start_index, int end_line, int end_index, int type, std::uint32_t color, const char* tooltip = "", int style = 0)
{
    int packed = static_cast<int>(color);
    distimgui::client::Call call("colortextedit", "AddSquiggle");
    call.i(&editor).i(&start_line).i(&start_index).i(&end_line).i(&end_index).i(&type).i(&packed).str(tooltip != nullptr ? tooltip : "").i(&style);
    call.exec();
}

inline void ClearSquiggles(int editor)
{
    distimgui::client::Call call("colortextedit", "ClearSquiggles");
    call.i(&editor);
    call.exec();
}

/* ------------------------------------------------------------------ change tracking */

/** Number of document changes reported by the editor's change callback since creation, plus each
 * SetText. Callbacks cannot cross the C ABI, so the host polls this counter. */
inline int GetChangeCount(int editor)
{
    distimgui::client::Call call("colortextedit", "GetChangeCount");
    call.i(&editor);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}
}  // namespace ImGuiColorTextEdit
