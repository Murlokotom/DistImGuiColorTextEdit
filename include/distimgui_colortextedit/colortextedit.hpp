#pragma once

/**
 * ImGuiColorTextEdit as a distimgui widget plugin.
 *
 * One public header for the three plugin modes, selected by a compile definition:
 *
 *   - DISTIMGUICOLORTEXTEDIT_STATIC: links the static plugin archive into the executable; the
 *     plugin uses the host's Dear ImGui directly (same compiler/CRT/ABI as the host).
 *   - DISTIMGUICOLORTEXTEDIT_SHARED: links the plugin DLL import library; the plugin uses the
 *     host's shared Dear ImGui runtime (host must be SINGLE_SHARED or SEPARATED_SHARED).
 *   - DISTIMGUICOLORTEXTEDIT_IPLUGIN (also the default when no mode macro is defined): the plugin
 *     is isolated behind the C ABI and the host UI tunnel; calls are no-ops/defaults when the
 *     plugin is not loaded. Works with every host packing mode.
 *
 * The plugin embeds the unmodified sources of https://github.com/goossens/ImGuiColorTextEdit.
 * The editor's classes stay inside the plugin: an editor is an opaque integer handle,
 * configuration is passed by value and strings are copied into a caller buffer.
 *
 *     int editor = ImGuiColorTextEdit::CreateEditor();
 *     ImGuiColorTextEdit::SetLanguage(editor, "C++");
 *     ImGuiColorTextEdit::SetText(editor, "int main() { return 0; }\n");
 *     // in your frame, inside a host window:
 *     ImGuiColorTextEdit::ShowEditor(editor, "source");
 *
 * Available(): true when the plugin is ready (always true in STATIC/SHARED; in IPLUGIN it checks
 * whether the plugin module is loaded). Initialize() registers the tunnel table idempotently in
 * STATIC/SHARED and returns true; in IPLUGIN it is a load check. Shutdown() is a no-op in all
 * modes.
 */

#if (defined(DISTIMGUICOLORTEXTEDIT_STATIC) && defined(DISTIMGUICOLORTEXTEDIT_SHARED)) ||  \
    (defined(DISTIMGUICOLORTEXTEDIT_STATIC) && defined(DISTIMGUICOLORTEXTEDIT_IPLUGIN)) || \
    (defined(DISTIMGUICOLORTEXTEDIT_SHARED) && defined(DISTIMGUICOLORTEXTEDIT_IPLUGIN))
#error "define at most one of DISTIMGUICOLORTEXTEDIT_STATIC, DISTIMGUICOLORTEXTEDIT_SHARED, DISTIMGUICOLORTEXTEDIT_IPLUGIN"
#endif
#if defined(DISTIMGUICOLORTEXTEDIT_STATIC) || defined(DISTIMGUICOLORTEXTEDIT_SHARED)
#define DISTIMGUICOLORTEXTEDIT_DIRECT 1
#endif
#if !defined(DISTIMGUICOLORTEXTEDIT_DIRECT) && !defined(DISTIMGUICOLORTEXTEDIT_IPLUGIN)
#define DISTIMGUICOLORTEXTEDIT_IPLUGIN 1
#endif

#include "imgui.h"

#if defined(DISTIMGUICOLORTEXTEDIT_DIRECT)
#include "ImGuiColorTextEdit/TextEditor.h"
extern "C" int distimgui_ct_register_tunnel();
#else
#include "sdk/distimgui_client.hpp"
#endif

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

/** True when the plugin is ready to be called (direct modes) or loaded (IPLUGIN). */
inline bool Available()
{
#if defined(DISTIMGUICOLORTEXTEDIT_DIRECT)
    return true;
#else
    distimgui_signature signature = {};
    return distimgui_call_describe("colortextedit", "CreateEditor", &signature) == DISTIMGUI_CALL_OK;
#endif
}

/** Lifecycle hook: registers the tunnel table in STATIC/SHARED; checks the loaded module in IPLUGIN. */
inline bool Initialize()
{
#if defined(DISTIMGUICOLORTEXTEDIT_DIRECT)
    return distimgui_ct_register_tunnel() == 0;
#else
    return Available();
#endif
}

/** Lifecycle hook: no-op in all modes (the library stays loaded). */
inline void Shutdown() {}

#if !defined(DISTIMGUICOLORTEXTEDIT_DIRECT)
namespace detail
{
class Call
{
public:
    Call(const char* module, const char* function)
        : call_(module, function)
    {
    }
    Call& i(int* value)
    {
        call_.i(value);
        return *this;
    }
    Call& f(float* value)
    {
        call_.f(value);
        return *this;
    }
    Call& d(double* value)
    {
        call_.d(value);
        return *this;
    }
    Call& b(int* value)
    {
        call_.b(value);
        return *this;
    }
    Call& str(const char* value)
    {
        call_.str(value);
        return *this;
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        call_.buf(value, capacity);
        return *this;
    }
    Call& v2(float* value)
    {
        call_.v2(value);
        return *this;
    }
    Call& v4(float* value)
    {
        call_.v4(value);
        return *this;
    }
    Call& floats(float* value, std::uint32_t count)
    {
        call_.floats(value, count);
        return *this;
    }
    Call& doubles(double* value, std::uint32_t count)
    {
        call_.doubles(value, count);
        return *this;
    }
    Call& ints(int* value, std::uint32_t count)
    {
        call_.ints(value, count);
        return *this;
    }
    Call& ptr(void* value)
    {
        call_.ptr(value);
        return *this;
    }
    int exec(int* result = nullptr)
    {
        return call_.exec(result);
    }
    const char* error() const
    {
        return call_.error();
    }
    static int describe(const char* module, const char* function, distimgui_signature* out)
    {
        return distimgui::client::Call::describe(module, function, out);
    }

private:
    distimgui::client::Call call_;
};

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
        ::ImGuiColorTextEdit::detail::Call call("colortextedit", function);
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
#endif

#if defined(DISTIMGUICOLORTEXTEDIT_DIRECT)
/* --- direct calls into the linked ImGuiColorTextEdit library (STATIC/SHARED) --- */
namespace detail
{
struct DirectEditor
{
    TextEditor* editor = nullptr;
    int changes = 0;
};

std::vector<DirectEditor*>& DirectEditors();

inline DirectEditor* DirectFromHandle(int handle)
{
    std::vector<DirectEditor*>& editors = DirectEditors();
    if (handle < 1 || static_cast<std::size_t>(handle) > editors.size())
    {
        return nullptr;
    }
    return editors[static_cast<std::size_t>(handle - 1)];
}
}  // namespace detail

inline int CreateEditor()
{
    detail::DirectEditor* instance = new detail::DirectEditor();
    instance->editor = new TextEditor();
    instance->editor->SetChangeCallback(
        [instance]()
        {
            instance->changes++;
        });
    detail::DirectEditors().push_back(instance);
    return static_cast<int>(detail::DirectEditors().size());
}

inline void DestroyEditor(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr)
    {
        return;
    }
    detail::DirectEditors()[static_cast<std::size_t>(editor - 1)] = nullptr;
    delete instance->editor;
    delete instance;
}

inline bool ShowEditor(int editor,
                       const char* title = "##editor",
                       const ImVec2& size = ImVec2(0.0f, 0.0f),
                       ImGuiChildFlags child_flags = ImGuiChildFlags_None,
                       ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr)
    {
        return false;
    }
    return instance->editor->Render(title != nullptr ? title : "##editor", size, child_flags, window_flags);
}

inline void SetFocus(int editor)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetFocus();
    }
}

inline void SetText(int editor, const char* utf8)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetText(std::string_view(utf8 != nullptr ? utf8 : ""));
        instance->changes++;
    }
}

inline std::string GetText(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? instance->editor->GetText() : std::string();
}

inline bool IsEmpty(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr && instance->editor->IsEmpty();
}

inline int GetLineCount(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? static_cast<int>(instance->editor->GetLineCount()) : 0;
}

inline std::string GetLineText(int editor, int line)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? instance->editor->GetLineText(static_cast<std::size_t>(line < 0 ? 0 : line)) : std::string();
}

inline std::string GetSectionText(int editor, int start_line, int start_index, int end_line, int end_index)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr)
    {
        return std::string();
    }
    const TextEditor::DocPos start(static_cast<std::size_t>(start_line < 0 ? 0 : start_line),
                                   static_cast<std::size_t>(start_index < 0 ? 0 : start_index));
    const TextEditor::DocPos end(static_cast<std::size_t>(end_line < 0 ? 0 : end_line), static_cast<std::size_t>(end_index < 0 ? 0 : end_index));
    return instance->editor->GetSectionText(start, end);
}

inline std::vector<std::string> GetLanguageNames()
{
    return TextEditor::GetRegisteredLanguages();
}

inline bool SetLanguage(int editor, const char* name)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr)
    {
        return false;
    }
    const TextEditor::Language* language = name != nullptr && name[0] != 0 ? TextEditor::LookupLanguage(name) : nullptr;
    if (name != nullptr && name[0] != 0 && language == nullptr)
    {
        return false;
    }
    instance->editor->SetLanguage(language);
    return true;
}

inline bool SetLanguageByExtension(int editor, const char* extension)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr)
    {
        return false;
    }
    const TextEditor::Language* language = TextEditor::LookupLanguageByExtension(extension != nullptr ? extension : "");
    if (language == nullptr)
    {
        return false;
    }
    instance->editor->SetLanguage(language);
    return true;
}

inline std::string GetLanguageName(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? instance->editor->GetLanguageName() : std::string();
}

inline int GetPaletteColorCount()
{
    return static_cast<int>(TextEditor::Color::count);
}

inline void SetDarkPalette(int editor)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetPalette(TextEditor::GetDarkPalette());
    }
}

inline void SetLightPalette(int editor)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetPalette(TextEditor::GetLightPalette());
    }
}

inline void SetPaletteColor(int editor, int color_index, std::uint32_t color)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr || color_index < 0 || color_index >= static_cast<int>(TextEditor::Color::count))
    {
        return;
    }
    TextEditor::Palette palette = instance->editor->GetPalette();
    palette[static_cast<std::size_t>(color_index)] = static_cast<ImU32>(color);
    instance->editor->SetPalette(palette);
}

inline std::uint32_t GetPaletteColor(int editor, int color_index)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr || color_index < 0 || color_index >= static_cast<int>(TextEditor::Color::count))
    {
        return 0u;
    }
    return static_cast<std::uint32_t>(instance->editor->GetPalette().get(static_cast<TextEditor::Color>(color_index)));
}

#define IMGUICT_DIRECT_BOOL_ACCESSORS(Setter, Getter, SetMethod, GetMethod) \
    inline void Setter(int editor, bool value)                              \
    {                                                                       \
        detail::DirectEditor* instance = detail::DirectFromHandle(editor);  \
        if (instance != nullptr)                                            \
        {                                                                   \
            instance->editor->SetMethod(value);                             \
        }                                                                   \
    }                                                                       \
    inline bool Getter(int editor)                                          \
    {                                                                       \
        detail::DirectEditor* instance = detail::DirectFromHandle(editor);  \
        return instance != nullptr && instance->editor->GetMethod();        \
    }

IMGUICT_DIRECT_BOOL_ACCESSORS(SetInsertSpacesOnTabs, IsInsertSpacesOnTabs, SetInsertSpacesOnTabs, IsInsertSpacesOnTabs)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetWordWrapEnabled, IsWordWrapEnabled, SetWordWrapEnabled, IsWordWrapEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetReadOnlyEnabled, IsReadOnlyEnabled, SetReadOnlyEnabled, IsReadOnlyEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetCaretsVisible, IsCaretsVisible, SetCaretsVisible, IsCaretsVisible)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetAutoIndentEnabled, IsAutoIndentEnabled, SetAutoIndentEnabled, IsAutoIndentEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetShowWhitespacesEnabled, IsShowWhitespacesEnabled, SetShowWhitespacesEnabled, IsShowWhitespacesEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetShowLineNumbersEnabled, IsShowLineNumbersEnabled, SetShowLineNumbersEnabled, IsShowLineNumbersEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetShowMiniMapEnabled, IsShowMiniMapEnabled, SetShowMiniMapEnabled, IsShowMiniMapEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetShowCurrentLineHighlightEnabled,
                              IsShowCurrentLineHighlightEnabled,
                              SetShowCurrentLineHighlightEnabled,
                              IsShowCurrentLineHighlightEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetShowMatchingBrackets, IsShowingMatchingBrackets, SetShowMatchingBrackets, IsShowingMatchingBrackets)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetShowCodeBlockLines, IsShowingCodeBlockLines, SetShowCodeBlockLines, IsShowingCodeBlockLines)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetCompletePairedGlyphs, IsCompletingPairedGlyphs, SetCompletePairedGlyphs, IsCompletingPairedGlyphs)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetLineFoldingEnabled, IsLineFoldingEnabled, SetLineFoldingEnabled, IsLineFoldingEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetOverwriteEnabled, IsOverwriteEnabled, SetOverwriteEnabled, IsOverwriteEnabled)
IMGUICT_DIRECT_BOOL_ACCESSORS(SetSmoothScrollingEnabled, IsSmoothScrollingEnabled, SetSmoothScrollingEnabled, IsSmoothScrollingEnabled)

#undef IMGUICT_DIRECT_BOOL_ACCESSORS

inline void SetTabSize(int editor, int value)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetTabSize(static_cast<std::size_t>(value > 0 ? value : 1));
    }
}

inline int GetTabSize(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? static_cast<int>(instance->editor->GetTabSize()) : 0;
}

inline void SetLineSpacing(int editor, float value)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetLineSpacing(value);
    }
}

inline float GetLineSpacing(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? instance->editor->GetLineSpacing() : 0.0f;
}

inline bool CanUndo(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr && instance->editor->CanUndo();
}

inline bool CanRedo(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr && instance->editor->CanRedo();
}

#define IMGUICT_DIRECT_ACTION(Method)                                          \
    inline void Method(int editor)                                             \
    {                                                                          \
        if (detail::DirectEditor* instance = detail::DirectFromHandle(editor)) \
        {                                                                      \
            instance->editor->Method();                                        \
        }                                                                      \
    }

IMGUICT_DIRECT_ACTION(Undo)
IMGUICT_DIRECT_ACTION(Redo)
IMGUICT_DIRECT_ACTION(Cut)
IMGUICT_DIRECT_ACTION(Copy)
IMGUICT_DIRECT_ACTION(Paste)
IMGUICT_DIRECT_ACTION(SelectAll)
IMGUICT_DIRECT_ACTION(ClearCursors)
IMGUICT_DIRECT_ACTION(ClearMarkers)
IMGUICT_DIRECT_ACTION(ClearSquiggles)

#undef IMGUICT_DIRECT_ACTION

inline void SetCursor(int editor, int line, int index)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->SetCursor(
            TextEditor::DocPos(static_cast<std::size_t>(line < 0 ? 0 : line), static_cast<std::size_t>(index < 0 ? 0 : index)));
    }
}

inline void GetCursorPosition(int editor, int* line, int* index)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    if (instance == nullptr)
    {
        if (line != nullptr)
        {
            *line = 0;
        }
        if (index != nullptr)
        {
            *index = 0;
        }
        return;
    }
    const TextEditor::DocPos pos = instance->editor->GetMainCursorPosition();
    if (line != nullptr)
    {
        *line = static_cast<int>(pos.line);
    }
    if (index != nullptr)
    {
        *index = static_cast<int>(pos.index);
    }
}

inline void ScrollToLine(int editor, int line, int alignment = 1)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        const TextEditor::Scroll scroll = alignment <= 0 ? TextEditor::Scroll::alignTop
                                        : alignment == 1 ? TextEditor::Scroll::alignMiddle
                                                         : TextEditor::Scroll::alignBottom;
        instance->editor->ScrollToLine(static_cast<std::size_t>(line < 0 ? 0 : line), scroll);
    }
}

inline void AddMarker(int editor, int line, std::uint32_t line_color, std::uint32_t text_color, const char* line_tooltip, const char* text_tooltip)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->AddMarker(static_cast<std::size_t>(line < 0 ? 0 : line),
                                    static_cast<ImU32>(line_color),
                                    static_cast<ImU32>(text_color),
                                    line_tooltip,
                                    text_tooltip);
    }
}

inline void AddSquiggle(
    int editor, int start_line, int start_index, int end_line, int end_index, int type, std::uint32_t color, const char* tooltip = "", int style = 0)
{
    if (detail::DirectEditor* instance = detail::DirectFromHandle(editor))
    {
        instance->editor->AddSquiggle(
            TextEditor::DocPos(static_cast<std::size_t>(start_line < 0 ? 0 : start_line),
                               static_cast<std::size_t>(start_index < 0 ? 0 : start_index)),
            TextEditor::DocPos(static_cast<std::size_t>(end_line < 0 ? 0 : end_line), static_cast<std::size_t>(end_index < 0 ? 0 : end_index)),
            static_cast<std::size_t>(type < 0 ? 0 : type),
            static_cast<ImU32>(color),
            tooltip,
            style == 1 ? TextEditor::SquiggleStyle::background : TextEditor::SquiggleStyle::wave);
    }
}

inline int GetChangeCount(int editor)
{
    detail::DirectEditor* instance = detail::DirectFromHandle(editor);
    return instance != nullptr ? instance->changes : 0;
}
#else
/* ------------------------------------------------------------------ lifecycle */

/** Creates an editor inside the plugin. Returns its handle (>= 1), or 0 when the plugin refuses. */
inline int CreateEditor()
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "CreateEditor");
    int editor = 0;
    return call.exec(&editor) == DISTIMGUI_CALL_OK ? editor : 0;
}

inline void DestroyEditor(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "DestroyEditor");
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
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "ShowEditor");
    call.i(&editor).str(title != nullptr ? title : "##editor").v2(size_xy).i(&child).i(&window);
    int changed = 0;
    return call.exec(&changed) == DISTIMGUI_CALL_OK && changed != 0;
}

/** Gives keyboard focus to the editor on the next ShowEditor. */
inline void SetFocus(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetFocus");
    call.i(&editor);
    call.exec();
}

/* ------------------------------------------------------------------ text */

/** Replaces the whole document (UTF-8). Does not create undo history. */
inline void SetText(int editor, const char* utf8)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetText");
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
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "IsEmpty");
    call.i(&editor);
    int empty = 0;
    return call.exec(&empty) == DISTIMGUI_CALL_OK && empty != 0;
}

inline int GetLineCount(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetLineCount");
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
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetLanguage");
    call.i(&editor).str(name != nullptr ? name : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline bool SetLanguageByExtension(int editor, const char* extension)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetLanguageByExtension");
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
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetPaletteColorCount");
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

inline void SetDarkPalette(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetDarkPalette");
    call.i(&editor);
    call.exec();
}

inline void SetLightPalette(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetLightPalette");
    call.i(&editor);
    call.exec();
}

/** color is 0xRRGGBBAA like ImU32. color_index is TextEditor::Color. */
inline void SetPaletteColor(int editor, int color_index, std::uint32_t color)
{
    int packed = static_cast<int>(color);
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetPaletteColor");
    call.i(&editor).i(&color_index).i(&packed);
    call.exec();
}

inline std::uint32_t GetPaletteColor(int editor, int color_index)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetPaletteColor");
    call.i(&editor).i(&color_index);
    int packed = 0;
    return call.exec(&packed) == DISTIMGUI_CALL_OK ? static_cast<std::uint32_t>(packed) : 0u;
}

/* ------------------------------------------------------------------ configuration */

#define IMGUICT_BOOL_ACCESSORS(Name, Setter, Getter, SetCall, GetCall)     \
    inline void Setter(int editor, bool value)                             \
    {                                                                      \
        int flag = value ? 1 : 0;                                          \
        ::ImGuiColorTextEdit::detail::Call call("colortextedit", SetCall); \
        call.i(&editor).i(&flag);                                          \
        call.exec();                                                       \
    }                                                                      \
    inline bool Getter(int editor)                                         \
    {                                                                      \
        ::ImGuiColorTextEdit::detail::Call call("colortextedit", GetCall); \
        call.i(&editor);                                                   \
        int flag = 0;                                                      \
        return call.exec(&flag) == DISTIMGUI_CALL_OK && flag != 0;         \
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
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetTabSize");
    call.i(&editor).i(&value);
    call.exec();
}

inline int GetTabSize(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetTabSize");
    call.i(&editor);
    int value = 0;
    return call.exec(&value) == DISTIMGUI_CALL_OK ? value : 0;
}

inline void SetLineSpacing(int editor, float value)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetLineSpacing");
    call.i(&editor).f(&value);
    call.exec();
}

inline float GetLineSpacing(int editor)
{
    float value = 0.0f;
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetLineSpacing");
    call.i(&editor).f(&value);
    call.exec();
    return value;
}

/* ------------------------------------------------------------------ editing */

inline bool CanUndo(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "CanUndo");
    call.i(&editor);
    int value = 0;
    return call.exec(&value) == DISTIMGUI_CALL_OK && value != 0;
}

inline bool CanRedo(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "CanRedo");
    call.i(&editor);
    int value = 0;
    return call.exec(&value) == DISTIMGUI_CALL_OK && value != 0;
}

inline void Undo(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "Undo");
    call.i(&editor);
    call.exec();
}

inline void Redo(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "Redo");
    call.i(&editor);
    call.exec();
}

inline void Cut(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "Cut");
    call.i(&editor);
    call.exec();
}

inline void Copy(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "Copy");
    call.i(&editor);
    call.exec();
}

inline void Paste(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "Paste");
    call.i(&editor);
    call.exec();
}

inline void SelectAll(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SelectAll");
    call.i(&editor);
    call.exec();
}

inline void ClearCursors(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "ClearCursors");
    call.i(&editor);
    call.exec();
}

inline void SetCursor(int editor, int line, int index)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "SetCursor");
    call.i(&editor).i(&line).i(&index);
    call.exec();
}

inline void GetCursorPosition(int editor, int* line, int* index)
{
    int fallback = 0;
    int* out_line = line != nullptr ? line : &fallback;
    int* out_index = index != nullptr ? index : &fallback;
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetCursorPosition");
    call.i(&editor).i(out_line).i(out_index);
    call.exec();
}

/** alignment: 0 = top, 1 = middle, 2 = bottom (TextEditor::Scroll). */
inline void ScrollToLine(int editor, int line, int alignment = 1)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "ScrollToLine");
    call.i(&editor).i(&line).i(&alignment);
    call.exec();
}

/* ------------------------------------------------------------------ markers and squiggles */

inline void AddMarker(int editor, int line, std::uint32_t line_color, std::uint32_t text_color, const char* line_tooltip, const char* text_tooltip)
{
    int line_col = static_cast<int>(line_color);
    int text_col = static_cast<int>(text_color);
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "AddMarker");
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
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "ClearMarkers");
    call.i(&editor);
    call.exec();
}

/** style: 0 = wave, 1 = background (TextEditor::SquiggleStyle). */
inline void AddSquiggle(
    int editor, int start_line, int start_index, int end_line, int end_index, int type, std::uint32_t color, const char* tooltip = "", int style = 0)
{
    int packed = static_cast<int>(color);
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "AddSquiggle");
    call.i(&editor).i(&start_line).i(&start_index).i(&end_line).i(&end_index).i(&type).i(&packed).str(tooltip != nullptr ? tooltip : "").i(&style);
    call.exec();
}

inline void ClearSquiggles(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "ClearSquiggles");
    call.i(&editor);
    call.exec();
}

/* ------------------------------------------------------------------ change tracking */

/** Number of document changes reported by the editor's change callback since creation, plus each
 * SetText. Callbacks cannot cross the C ABI, so the host polls this counter. */
inline int GetChangeCount(int editor)
{
    ::ImGuiColorTextEdit::detail::Call call("colortextedit", "GetChangeCount");
    call.i(&editor);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}
#endif
}  // namespace ImGuiColorTextEdit
