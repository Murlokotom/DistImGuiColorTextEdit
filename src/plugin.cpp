// ImGuiColorTextEdit as an isolated distimgui widget plugin (host services version 5, UI tunnel v4).
//
// The unmodified upstream sources (third_party/ImGuiColorTextEdit) are compiled against the host's
// Dear ImGui headers for types, enums and flags only; no Dear ImGui source is compiled into or
// linked by the plugin. Every Dear ImGui call is implemented by imgui_tunnel_shim.cpp and forwarded
// to the host through distimgui_ui_tunnel, which executes it on the host's own Dear ImGui context
// and current window. The plugin never imports Dear ImGui or distimgui from the host; it owns its
// heap (static libstdc++) and talks to the host only through the C services table.
//
// The tunnel module "colortextedit" exposes free functions instead of the editor's classes; every
// editor instance lives inside the plugin behind an integer handle.

#include "imgui.h"
#include "imgui_internal.h"

#include "TextEditor.h"
#include "tunnel/distimgui_tunnel.h"

#if defined(DISTIMGUICOLORTEXTEDIT_DIRECT)
#define DISTIMGUICT_DIRECT 1
#include "host/distimgui_host_services.h"
#else
#include "imgui_tunnel_shim.h"

#include "host/distimgui_host.h"
#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "sdk/distimgui_sdk.hpp"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace
{
#if !defined(DISTIMGUICT_DIRECT)
const distimgui_host_services* g_host = nullptr;
#endif

struct EditorInstance
{
    TextEditor* editor = nullptr;
    int32_t changes = 0;
};

struct PluginState
{
#if !defined(DISTIMGUICT_DIRECT)
    const distimgui_host_services* host = nullptr;
#endif
    std::vector<EditorInstance*> editors;  // handle = index + 1
};

PluginState* g_state = nullptr;

/* ------------------------------------------------------------------ editor instances */

EditorInstance* MakeInstance()
{
    EditorInstance* instance = new EditorInstance();
    instance->editor = new TextEditor();
    instance->editor->SetChangeCallback(
        [instance]()
        {
            instance->changes++;
        });
    return instance;
}

void DestroyInstance(EditorInstance* instance)
{
    if (instance == nullptr)
    {
        return;
    }
    delete instance->editor;
    instance->editor = nullptr;
    delete instance;
}

EditorInstance* FromHandle(int32_t handle)
{
    if (g_state == nullptr || handle < 1 || static_cast<std::size_t>(handle) > g_state->editors.size())
    {
        return nullptr;
    }
    return g_state->editors[static_cast<std::size_t>(handle - 1)];
}

int32_t ToHandle(EditorInstance* instance)
{
    if (g_state == nullptr || instance == nullptr)
    {
        return 0;
    }
    for (std::size_t i = 0; i < g_state->editors.size(); i++)
    {
        if (g_state->editors[i] == instance)
        {
            return static_cast<int32_t>(i + 1);
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ rendering one editor */

// Runs the unmodified upstream TextEditor::Render() on the host's current Dear ImGui window. Every
// ImGui call it makes is implemented by imgui_tunnel_shim.cpp and forwarded to the host through the
// UI tunnel; nothing is rendered into a private copy of Dear ImGui.
int32_t
RenderEditor(EditorInstance* instance, const char* title, float width, float height, int32_t child_flags, int32_t window_flags, int32_t* changed_out)
{
#if defined(DISTIMGUICT_DIRECT)
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const bool changed = instance->editor->Render(
        title, ImVec2(width, height), static_cast<ImGuiChildFlags>(child_flags), static_cast<ImGuiWindowFlags>(window_flags));
#else
    if (g_host == nullptr || instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    ImGuiTunnel_BeginFrame();
    const bool changed = instance->editor->Render(
        title, ImVec2(width, height), static_cast<ImGuiChildFlags>(child_flags), static_cast<ImGuiWindowFlags>(window_flags));
    ImGuiTunnel_EndFrame();
#endif
    if (changed_out != nullptr)
    {
        *changed_out = changed ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ tunnel argument helpers */

int32_t Arity(uint32_t count, uint32_t expected)
{
    return count < expected ? DISTIMGUI_CALL_TOO_FEW_ARGS : DISTIMGUI_CALL_TOO_MANY_ARGS;
}

bool IntArg(const distimgui_arg& arg, int32_t** out)
{
    if (arg.kind != DISTIMGUI_ARG_INT || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<int32_t*>(arg.value);
    return true;
}

bool FloatArg(const distimgui_arg& arg, float** out)
{
    if (arg.kind != DISTIMGUI_ARG_FLOAT || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<float*>(arg.value);
    return true;
}

bool StrArg(const distimgui_arg& arg, const char** out)
{
    if (arg.kind != DISTIMGUI_ARG_STR || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<const char*>(arg.value);
    return true;
}

bool BufArg(const distimgui_arg& arg, char** out)
{
    if (arg.kind != DISTIMGUI_ARG_BUF || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<char*>(arg.value);
    return true;
}

bool Vec2Arg(const distimgui_arg& arg, float** out)
{
    if (arg.kind != DISTIMGUI_ARG_VEC2 || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<float*>(arg.value);
    return true;
}

void WriteString(const std::string& text, distimgui_arg* arg, int32_t* result)
{
    char* buffer = static_cast<char*>(arg->value);
    const uint32_t capacity = arg->capacity;
    if (buffer != nullptr && capacity > 0u)
    {
        const std::size_t copy = text.size() < capacity - 1u ? text.size() : capacity - 1u;
        if (copy != 0u)
        {
            std::memcpy(buffer, text.data(), copy);
        }
        buffer[copy] = '\0';
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(text.size());
    }
}

int32_t SingleHandle(distimgui_arg* args, uint32_t count, EditorInstance** out)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    *out = instance;
    return DISTIMGUI_CALL_OK;
}

int32_t HandleAndInt(distimgui_arg* args, uint32_t count, EditorInstance** out, int32_t** value)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    *out = instance;
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ lifecycle adapters */

int32_t AdaptCreateEditor(distimgui_arg* /*args*/, uint32_t count, int32_t* result)
{
    if (count != 0u)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    if (g_state == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    EditorInstance* instance = MakeInstance();
    g_state->editors.push_back(instance);
    if (result != nullptr)
    {
        *result = ToHandle(instance);
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptDestroyEditor(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    int32_t* handle = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (g_state == nullptr || *handle < 1 || static_cast<std::size_t>(*handle) > g_state->editors.size())
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    EditorInstance* instance = g_state->editors[static_cast<std::size_t>(*handle - 1)];
    g_state->editors[static_cast<std::size_t>(*handle - 1)] = nullptr;
    DestroyInstance(instance);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptShowEditor(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count < 1u)
    {
        return DISTIMGUI_CALL_TOO_FEW_ARGS;
    }
    if (count > 5u)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    int32_t* handle = nullptr;
    const char* title = "##editor";
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (count > 1u && !StrArg(args[1], &title))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    float* size = nullptr;
    int32_t* child_flags = nullptr;
    int32_t* window_flags = nullptr;
    if (count > 2u && !Vec2Arg(args[2], &size))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (count > 3u && !IntArg(args[3], &child_flags))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (count > 4u && !IntArg(args[4], &window_flags))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    return RenderEditor(instance,
                        title,
                        size != nullptr ? size[0] : 0.0f,
                        size != nullptr ? size[1] : 0.0f,
                        child_flags != nullptr ? *child_flags : 0,
                        window_flags != nullptr ? *window_flags
                                                : static_cast<int32_t>(ImGuiWindowFlags_NoMove | ImGuiWindowFlags_HorizontalScrollbar),
                        result);
}

int32_t AdaptSetFocus(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    instance->editor->SetFocus();
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ text adapters */

int32_t AdaptSetText(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* text = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &text))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    instance->editor->SetText(std::string_view(text));
    instance->changes++;
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetText(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(instance->editor->GetText(), &args[1], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptIsEmpty(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (result != nullptr)
    {
        *result = instance->editor->IsEmpty() ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetLineCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(instance->editor->GetLineCount());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetLineText(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* line = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &line) || !BufArg(args[2], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(instance->editor->GetLineText(line != nullptr ? static_cast<std::size_t>(*line) : 0u), &args[2], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetSectionText(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 6u)
    {
        return Arity(count, 6u);
    }
    int32_t* handle = nullptr;
    int32_t* start_line = nullptr;
    int32_t* start_index = nullptr;
    int32_t* end_line = nullptr;
    int32_t* end_index = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &start_line) || !IntArg(args[2], &start_index) || !IntArg(args[3], &end_line) ||
        !IntArg(args[4], &end_index) || !BufArg(args[5], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const TextEditor::DocPos start(static_cast<std::size_t>(*start_line), static_cast<std::size_t>(*start_index));
    const TextEditor::DocPos end(static_cast<std::size_t>(*end_line), static_cast<std::size_t>(*end_index));
    WriteString(instance->editor->GetSectionText(start, end), &args[5], result);
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ language adapters */

const std::string& LanguageNames()
{
    static const std::string joined = []()
    {
        const std::vector<std::string> names = TextEditor::GetRegisteredLanguages();
        std::string out;
        for (std::size_t i = 0; i < names.size(); i++)
        {
            if (i != 0u)
            {
                out += '\n';
            }
            out += names[i];
        }
        return out;
    }();
    return joined;
}

int32_t AdaptGetLanguageNames(distimgui_arg* args, uint32_t count, int32_t* result)
{
    char* buffer = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!BufArg(args[0], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    WriteString(LanguageNames(), &args[0], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetLanguage(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* name = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &name))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const TextEditor::Language* language = name[0] != '\0' ? TextEditor::LookupLanguage(name) : nullptr;
    if (name[0] != '\0' && language == nullptr)
    {
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    instance->editor->SetLanguage(language);
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetLanguageByExtension(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* extension = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &extension))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const TextEditor::Language* language = TextEditor::LookupLanguageByExtension(extension);
    if (language == nullptr)
    {
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    instance->editor->SetLanguage(language);
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetLanguageName(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(instance->editor->GetLanguageName(), &args[1], result);
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ palette adapters */

int32_t AdaptGetPaletteColorCount(distimgui_arg* /*args*/, uint32_t count, int32_t* result)
{
    if (count != 0u)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(TextEditor::Color::count);
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetDarkPalette(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    instance->editor->SetPalette(TextEditor::GetDarkPalette());
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetLightPalette(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    instance->editor->SetPalette(TextEditor::GetLightPalette());
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetPaletteColor(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* index = nullptr;
    int32_t* color = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &index) || !IntArg(args[2], &color))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (*index < 0 || *index >= static_cast<int32_t>(TextEditor::Color::count))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    TextEditor::Palette palette = instance->editor->GetPalette();
    palette[static_cast<std::size_t>(*index)] = static_cast<ImU32>(*color);
    instance->editor->SetPalette(palette);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetPaletteColor(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    int32_t* index = nullptr;
    const int32_t code = HandleAndInt(args, count, &instance, &index);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (*index < 0 || *index >= static_cast<int32_t>(TextEditor::Color::count))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(instance->editor->GetPalette().get(static_cast<TextEditor::Color>(*index)));
    }
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ configuration adapters */

#define SET_BOOL_ADAPTER(AdapterName, Method)                                     \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* /*result*/) \
    {                                                                             \
        EditorInstance* instance = nullptr;                                       \
        int32_t* value = nullptr;                                                 \
        const int32_t code = HandleAndInt(args, count, &instance, &value);        \
        if (code != DISTIMGUI_CALL_OK)                                            \
        {                                                                         \
            return code;                                                          \
        }                                                                         \
        instance->editor->Method(*value != 0);                                    \
        return DISTIMGUI_CALL_OK;                                                 \
    }

#define GET_BOOL_ADAPTER(AdapterName, Method)                                 \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* result) \
    {                                                                         \
        EditorInstance* instance = nullptr;                                   \
        const int32_t code = SingleHandle(args, count, &instance);            \
        if (code != DISTIMGUI_CALL_OK)                                        \
        {                                                                     \
            return code;                                                      \
        }                                                                     \
        if (result != nullptr)                                                \
        {                                                                     \
            *result = instance->editor->Method() ? 1 : 0;                     \
        }                                                                     \
        return DISTIMGUI_CALL_OK;                                             \
    }

SET_BOOL_ADAPTER(AdaptSetInsertSpacesOnTabs, SetInsertSpacesOnTabs)
GET_BOOL_ADAPTER(AdaptIsInsertSpacesOnTabs, IsInsertSpacesOnTabs)
SET_BOOL_ADAPTER(AdaptSetWordWrapEnabled, SetWordWrapEnabled)
GET_BOOL_ADAPTER(AdaptIsWordWrapEnabled, IsWordWrapEnabled)
SET_BOOL_ADAPTER(AdaptSetReadOnlyEnabled, SetReadOnlyEnabled)
GET_BOOL_ADAPTER(AdaptIsReadOnlyEnabled, IsReadOnlyEnabled)
SET_BOOL_ADAPTER(AdaptSetCaretsVisible, SetCaretsVisible)
GET_BOOL_ADAPTER(AdaptIsCaretsVisible, IsCaretsVisible)
SET_BOOL_ADAPTER(AdaptSetAutoIndentEnabled, SetAutoIndentEnabled)
GET_BOOL_ADAPTER(AdaptIsAutoIndentEnabled, IsAutoIndentEnabled)
SET_BOOL_ADAPTER(AdaptSetShowWhitespacesEnabled, SetShowWhitespacesEnabled)
GET_BOOL_ADAPTER(AdaptIsShowWhitespacesEnabled, IsShowWhitespacesEnabled)
SET_BOOL_ADAPTER(AdaptSetShowLineNumbersEnabled, SetShowLineNumbersEnabled)
GET_BOOL_ADAPTER(AdaptIsShowLineNumbersEnabled, IsShowLineNumbersEnabled)
SET_BOOL_ADAPTER(AdaptSetShowMiniMapEnabled, SetShowMiniMapEnabled)
GET_BOOL_ADAPTER(AdaptIsShowMiniMapEnabled, IsShowMiniMapEnabled)
SET_BOOL_ADAPTER(AdaptSetShowCurrentLineHighlightEnabled, SetShowCurrentLineHighlightEnabled)
GET_BOOL_ADAPTER(AdaptIsShowCurrentLineHighlightEnabled, IsShowCurrentLineHighlightEnabled)
SET_BOOL_ADAPTER(AdaptSetShowMatchingBrackets, SetShowMatchingBrackets)
GET_BOOL_ADAPTER(AdaptIsShowingMatchingBrackets, IsShowingMatchingBrackets)
SET_BOOL_ADAPTER(AdaptSetShowCodeBlockLines, SetShowCodeBlockLines)
GET_BOOL_ADAPTER(AdaptIsShowingCodeBlockLines, IsShowingCodeBlockLines)
SET_BOOL_ADAPTER(AdaptSetCompletePairedGlyphs, SetCompletePairedGlyphs)
GET_BOOL_ADAPTER(AdaptIsCompletingPairedGlyphs, IsCompletingPairedGlyphs)
SET_BOOL_ADAPTER(AdaptSetLineFoldingEnabled, SetLineFoldingEnabled)
GET_BOOL_ADAPTER(AdaptIsLineFoldingEnabled, IsLineFoldingEnabled)
SET_BOOL_ADAPTER(AdaptSetOverwriteEnabled, SetOverwriteEnabled)
GET_BOOL_ADAPTER(AdaptIsOverwriteEnabled, IsOverwriteEnabled)
SET_BOOL_ADAPTER(AdaptSetSmoothScrollingEnabled, SetSmoothScrollingEnabled)
GET_BOOL_ADAPTER(AdaptIsSmoothScrollingEnabled, IsSmoothScrollingEnabled)

#undef SET_BOOL_ADAPTER
#undef GET_BOOL_ADAPTER

int32_t AdaptSetTabSize(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    EditorInstance* instance = nullptr;
    int32_t* value = nullptr;
    const int32_t code = HandleAndInt(args, count, &instance, &value);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    instance->editor->SetTabSize(*value > 0 ? static_cast<std::size_t>(*value) : 1u);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetTabSize(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(instance->editor->GetTabSize());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetLineSpacing(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    float* value = nullptr;
    if (!IntArg(args[0], &handle) || !FloatArg(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    instance->editor->SetLineSpacing(*value);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetLineSpacing(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    float* value = nullptr;
    if (!IntArg(args[0], &handle) || !FloatArg(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    *value = instance->editor->GetLineSpacing();
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ editing adapters */

int32_t AdaptCanUndo(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (result != nullptr)
    {
        *result = instance->editor->CanUndo() ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptCanRedo(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (result != nullptr)
    {
        *result = instance->editor->CanRedo() ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

#define ACTION_ADAPTER(AdapterName, Method)                                       \
    int32_t AdapterName(distimgui_arg* args, uint32_t count, int32_t* /*result*/) \
    {                                                                             \
        EditorInstance* instance = nullptr;                                       \
        const int32_t code = SingleHandle(args, count, &instance);                \
        if (code != DISTIMGUI_CALL_OK)                                            \
        {                                                                         \
            return code;                                                          \
        }                                                                         \
        instance->editor->Method();                                               \
        return DISTIMGUI_CALL_OK;                                                 \
    }

ACTION_ADAPTER(AdaptUndo, Undo)
ACTION_ADAPTER(AdaptRedo, Redo)
ACTION_ADAPTER(AdaptCut, Cut)
ACTION_ADAPTER(AdaptCopy, Copy)
ACTION_ADAPTER(AdaptPaste, Paste)
ACTION_ADAPTER(AdaptSelectAll, SelectAll)
ACTION_ADAPTER(AdaptClearCursors, ClearCursors)

#undef ACTION_ADAPTER

int32_t AdaptSetCursor(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* line = nullptr;
    int32_t* index = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &line) || !IntArg(args[2], &index))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    instance->editor->SetCursor(
        TextEditor::DocPos(static_cast<std::size_t>(*line < 0 ? 0 : *line), static_cast<std::size_t>(*index < 0 ? 0 : *index)));
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetCursorPosition(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* line = nullptr;
    int32_t* index = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &line) || !IntArg(args[2], &index))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const TextEditor::DocPos pos = instance->editor->GetMainCursorPosition();
    *line = static_cast<int32_t>(pos.line);
    *index = static_cast<int32_t>(pos.index);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScrollToLine(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* line = nullptr;
    int32_t* alignment = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &line) || !IntArg(args[2], &alignment))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    const TextEditor::Scroll scroll = *alignment <= 0 ? TextEditor::Scroll::alignTop
                                    : *alignment == 1 ? TextEditor::Scroll::alignMiddle
                                                      : TextEditor::Scroll::alignBottom;
    instance->editor->ScrollToLine(static_cast<std::size_t>(*line < 0 ? 0 : *line), scroll);
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ markers and squiggles */

int32_t AdaptAddMarker(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 6u)
    {
        return Arity(count, 6u);
    }
    int32_t* handle = nullptr;
    int32_t* line = nullptr;
    int32_t* line_color = nullptr;
    int32_t* text_color = nullptr;
    const char* line_tooltip = nullptr;
    const char* text_tooltip = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &line) || !IntArg(args[2], &line_color) || !IntArg(args[3], &text_color) ||
        !StrArg(args[4], &line_tooltip) || !StrArg(args[5], &text_tooltip))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    instance->editor->AddMarker(static_cast<std::size_t>(*line < 0 ? 0 : *line),
                                static_cast<ImU32>(*line_color),
                                static_cast<ImU32>(*text_color),
                                line_tooltip,
                                text_tooltip);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptClearMarkers(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    instance->editor->ClearMarkers();
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptAddSquiggle(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 9u)
    {
        return Arity(count, 9u);
    }
    int32_t* handle = nullptr;
    int32_t* start_line = nullptr;
    int32_t* start_index = nullptr;
    int32_t* end_line = nullptr;
    int32_t* end_index = nullptr;
    int32_t* type = nullptr;
    int32_t* color = nullptr;
    const char* tooltip = nullptr;
    int32_t* style = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &start_line) || !IntArg(args[2], &start_index) || !IntArg(args[3], &end_line) ||
        !IntArg(args[4], &end_index) || !IntArg(args[5], &type) || !IntArg(args[6], &color) || !StrArg(args[7], &tooltip) || !IntArg(args[8], &style))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    EditorInstance* instance = FromHandle(*handle);
    if (instance == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    instance->editor->AddSquiggle(
        TextEditor::DocPos(static_cast<std::size_t>(*start_line < 0 ? 0 : *start_line),
                           static_cast<std::size_t>(*start_index < 0 ? 0 : *start_index)),
        TextEditor::DocPos(static_cast<std::size_t>(*end_line < 0 ? 0 : *end_line), static_cast<std::size_t>(*end_index < 0 ? 0 : *end_index)),
        static_cast<std::size_t>(*type < 0 ? 0 : *type),
        static_cast<ImU32>(*color),
        tooltip,
        *style == 1 ? TextEditor::SquiggleStyle::background : TextEditor::SquiggleStyle::wave);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptClearSquiggles(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    instance->editor->ClearSquiggles();
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetChangeCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    EditorInstance* instance = nullptr;
    const int32_t code = SingleHandle(args, count, &instance);
    if (code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (result != nullptr)
    {
        *result = instance->changes;
    }
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ tunnel table */

const uint32_t kOneInt[] = {DISTIMGUI_ARG_INT};
const uint32_t kIntInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kIntIntInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kIntFloat[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_FLOAT};
const uint32_t kIntStr[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR};
const uint32_t kIntBuf[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_BUF};
const uint32_t kBuf[] = {DISTIMGUI_ARG_BUF};
const uint32_t kIntIntBuf[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_BUF};
const uint32_t kSectionBuf[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_BUF};
const uint32_t kShow[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_VEC2, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kCursor[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kMarker[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_STR};
const uint32_t kSquiggle[] = {DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_INT,
                              DISTIMGUI_ARG_STR,
                              DISTIMGUI_ARG_INT};

const distimgui_tunnel_entry kEntries[] = {
    {"CreateEditor", 0u, 0u, 1u, nullptr, &AdaptCreateEditor},
    {"DestroyEditor", 1u, 1u, 0u, kOneInt, &AdaptDestroyEditor},
    {"ShowEditor", 1u, 5u, 1u, kShow, &AdaptShowEditor},
    {"SetFocus", 1u, 1u, 0u, kOneInt, &AdaptSetFocus},
    {"SetText", 2u, 2u, 0u, kIntStr, &AdaptSetText},
    {"GetText", 2u, 2u, 1u, kIntBuf, &AdaptGetText},
    {"IsEmpty", 1u, 1u, 1u, kOneInt, &AdaptIsEmpty},
    {"GetLineCount", 1u, 1u, 1u, kOneInt, &AdaptGetLineCount},
    {"GetLineText", 3u, 3u, 1u, kIntIntBuf, &AdaptGetLineText},
    {"GetSectionText", 6u, 6u, 1u, kSectionBuf, &AdaptGetSectionText},
    {"GetLanguageNames", 1u, 1u, 1u, kBuf, &AdaptGetLanguageNames},
    {"SetLanguage", 2u, 2u, 1u, kIntStr, &AdaptSetLanguage},
    {"SetLanguageByExtension", 2u, 2u, 1u, kIntStr, &AdaptSetLanguageByExtension},
    {"GetLanguageName", 2u, 2u, 1u, kIntBuf, &AdaptGetLanguageName},
    {"GetPaletteColorCount", 0u, 0u, 1u, nullptr, &AdaptGetPaletteColorCount},
    {"SetDarkPalette", 1u, 1u, 0u, kOneInt, &AdaptSetDarkPalette},
    {"SetLightPalette", 1u, 1u, 0u, kOneInt, &AdaptSetLightPalette},
    {"SetPaletteColor", 3u, 3u, 0u, kIntIntInt, &AdaptSetPaletteColor},
    {"GetPaletteColor", 2u, 2u, 1u, kIntInt, &AdaptGetPaletteColor},
    {"SetInsertSpacesOnTabs", 2u, 2u, 0u, kIntInt, &AdaptSetInsertSpacesOnTabs},
    {"IsInsertSpacesOnTabs", 1u, 1u, 1u, kOneInt, &AdaptIsInsertSpacesOnTabs},
    {"SetWordWrapEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetWordWrapEnabled},
    {"IsWordWrapEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsWordWrapEnabled},
    {"SetReadOnlyEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetReadOnlyEnabled},
    {"IsReadOnlyEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsReadOnlyEnabled},
    {"SetCaretsVisible", 2u, 2u, 0u, kIntInt, &AdaptSetCaretsVisible},
    {"IsCaretsVisible", 1u, 1u, 1u, kOneInt, &AdaptIsCaretsVisible},
    {"SetAutoIndentEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetAutoIndentEnabled},
    {"IsAutoIndentEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsAutoIndentEnabled},
    {"SetShowWhitespacesEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetShowWhitespacesEnabled},
    {"IsShowWhitespacesEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsShowWhitespacesEnabled},
    {"SetShowLineNumbersEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetShowLineNumbersEnabled},
    {"IsShowLineNumbersEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsShowLineNumbersEnabled},
    {"SetShowMiniMapEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetShowMiniMapEnabled},
    {"IsShowMiniMapEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsShowMiniMapEnabled},
    {"SetShowCurrentLineHighlightEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetShowCurrentLineHighlightEnabled},
    {"IsShowCurrentLineHighlightEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsShowCurrentLineHighlightEnabled},
    {"SetShowMatchingBrackets", 2u, 2u, 0u, kIntInt, &AdaptSetShowMatchingBrackets},
    {"IsShowingMatchingBrackets", 1u, 1u, 1u, kOneInt, &AdaptIsShowingMatchingBrackets},
    {"SetShowCodeBlockLines", 2u, 2u, 0u, kIntInt, &AdaptSetShowCodeBlockLines},
    {"IsShowingCodeBlockLines", 1u, 1u, 1u, kOneInt, &AdaptIsShowingCodeBlockLines},
    {"SetCompletePairedGlyphs", 2u, 2u, 0u, kIntInt, &AdaptSetCompletePairedGlyphs},
    {"IsCompletingPairedGlyphs", 1u, 1u, 1u, kOneInt, &AdaptIsCompletingPairedGlyphs},
    {"SetLineFoldingEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetLineFoldingEnabled},
    {"IsLineFoldingEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsLineFoldingEnabled},
    {"SetOverwriteEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetOverwriteEnabled},
    {"IsOverwriteEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsOverwriteEnabled},
    {"SetSmoothScrollingEnabled", 2u, 2u, 0u, kIntInt, &AdaptSetSmoothScrollingEnabled},
    {"IsSmoothScrollingEnabled", 1u, 1u, 1u, kOneInt, &AdaptIsSmoothScrollingEnabled},
    {"SetTabSize", 2u, 2u, 0u, kIntInt, &AdaptSetTabSize},
    {"GetTabSize", 1u, 1u, 1u, kOneInt, &AdaptGetTabSize},
    {"SetLineSpacing", 2u, 2u, 0u, kIntFloat, &AdaptSetLineSpacing},
    {"GetLineSpacing", 2u, 2u, 0u, kIntFloat, &AdaptGetLineSpacing},
    {"CanUndo", 1u, 1u, 1u, kOneInt, &AdaptCanUndo},
    {"CanRedo", 1u, 1u, 1u, kOneInt, &AdaptCanRedo},
    {"Undo", 1u, 1u, 0u, kOneInt, &AdaptUndo},
    {"Redo", 1u, 1u, 0u, kOneInt, &AdaptRedo},
    {"Cut", 1u, 1u, 0u, kOneInt, &AdaptCut},
    {"Copy", 1u, 1u, 0u, kOneInt, &AdaptCopy},
    {"Paste", 1u, 1u, 0u, kOneInt, &AdaptPaste},
    {"SelectAll", 1u, 1u, 0u, kOneInt, &AdaptSelectAll},
    {"ClearCursors", 1u, 1u, 0u, kOneInt, &AdaptClearCursors},
    {"SetCursor", 3u, 3u, 0u, kCursor, &AdaptSetCursor},
    {"GetCursorPosition", 3u, 3u, 0u, kCursor, &AdaptGetCursorPosition},
    {"ScrollToLine", 3u, 3u, 0u, kCursor, &AdaptScrollToLine},
    {"AddMarker", 6u, 6u, 0u, kMarker, &AdaptAddMarker},
    {"ClearMarkers", 1u, 1u, 0u, kOneInt, &AdaptClearMarkers},
    {"AddSquiggle", 9u, 9u, 0u, kSquiggle, &AdaptAddSquiggle},
    {"ClearSquiggles", 1u, 1u, 0u, kOneInt, &AdaptClearSquiggles},
    {"GetChangeCount", 1u, 1u, 1u, kOneInt, &AdaptGetChangeCount},
};

#if defined(DISTIMGUICT_DIRECT)
#if defined(DISTIMGUICOLORTEXTEDIT_SHARED) && defined(_WIN32)
#define DISTIMGUI_PLUGIN_EXPORT __declspec(dllexport)
#elif !defined(_WIN32)
#define DISTIMGUI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define DISTIMGUI_PLUGIN_EXPORT
#endif

extern "C" DISTIMGUI_PLUGIN_EXPORT int distimgui_ct_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result)
{
    if (function == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (g_state == nullptr)
    {
        g_state = new PluginState();
    }
    for (const distimgui_tunnel_entry& entry : kEntries)
    {
        if (entry.name != nullptr && std::strcmp(entry.name, function) == 0)
        {
            return entry.adapter(args, count, result);
        }
    }
    return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
}
}  // namespace

extern "C" DISTIMGUI_PLUGIN_EXPORT int distimgui_ct_register_tunnel()
{
    const distimgui_host_services* host = distimgui_host_services_instance();
    if (host == nullptr || host->tunnel_register == nullptr)
    {
        return 1;
    }
    return host->tunnel_register(host->user, "colortextedit", kEntries, static_cast<std::uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) == 0 ? 0
                                                                                                                                                 : 1;
}
#else
/* ------------------------------------------------------------------ plugin lifecycle */

const char* CompilerName()
{
#if defined(__clang__)
    return "clang " __clang_version__;
#elif defined(__GNUC__)
    return "gcc " __VERSION__;
#else
    return "unknown";
#endif
}

int32_t PluginInit(const distimgui_host_services* host, void** out_state, const char** out_reason)
{
    if (out_state != nullptr)
    {
        *out_state = nullptr;
    }
    if (host == nullptr || out_state == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services are missing";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    const distimgui_ui_tunnel* ui = host->ui;
    if (host->version < 5u || host->struct_size < sizeof(distimgui_host_services) || ui == nullptr || ui->struct_size < sizeof(distimgui_ui_tunnel) ||
        ui->version < DISTIMGUI_UI_TUNNEL_VERSION || ui->get_frame_state == nullptr || ui->set_want_capture_mouse == nullptr ||
        ui->begin_child == nullptr || ui->end_child == nullptr || ui->input_text == nullptr || ui->draw_rect_filled == nullptr ||
        ui->draw_line == nullptr || ui->draw_text == nullptr || ui->draw_glyph == nullptr || ui->calc_text_size == nullptr ||
        ui->is_key_down == nullptr || ui->push_clip_rect == nullptr || ui->pop_clip_rect == nullptr || host->io_get_clipboard == nullptr ||
        host->io_set_clipboard == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services version 5 (the UI tunnel for Dear ImGui widgets) are required";
        }
        return DISTIMGUI_PLUGIN_UNSUPPORTED;
    }

    PluginState* state = new PluginState();
    state->host = host;
    g_host = host;
    g_state = state;
    ImGuiTunnel_SetHost(host);
    if (host->tunnel_register(host->user, "colortextedit", kEntries, static_cast<uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) != 0)
    {
        g_state = nullptr;
        g_host = nullptr;
        ImGuiTunnel_SetHost(nullptr);
        delete state;
        if (out_reason != nullptr)
        {
            *out_reason = "tunnel registration failed";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    *out_state = state;
    return DISTIMGUI_PLUGIN_OK;
}

void PluginShutdown(void* state_ptr)
{
    PluginState* state = static_cast<PluginState*>(state_ptr);
    if (state == nullptr)
    {
        return;
    }
    for (EditorInstance* instance : state->editors)
    {
        DestroyInstance(instance);
    }
    state->editors.clear();
    delete state;
    g_state = nullptr;
    g_host = nullptr;
    ImGuiTunnel_SetHost(nullptr);
}

const char* PluginManifest()
{
    static const std::string manifest = []()
    {
        distimgui::sdk::Manifest m("colortextedit", "ImGuiColorTextEdit isolated widget", "1.93.1", CompilerName());
        m.services(5, 5)
            .capability("widgets", "true")
            .capability("text_editor", "true")
            .capability("ui_tunnel", "4")
            .requirement("host_services", "5")
            .widget("colortextedit", "CreateEditor", "", 0, 0, "int", "Creates an editor inside the plugin; returns its handle (0 on failure)")
            .widget("colortextedit", "DestroyEditor", "int", 1, 1, "void", "Destroys an editor and releases its resources")
            .widget("colortextedit",
                    "ShowEditor",
                    "int,str,vec2,int,int",
                    1,
                    5,
                    "int",
                    "Shows the editor in the current host window (title, size, child flags, window flags); returns 1 when changed")
            .widget("colortextedit", "SetFocus", "int", 1, 1, "void", "Gives keyboard focus to the editor on the next ShowEditor")
            .widget("colortextedit", "SetText", "int,str", 2, 2, "void", "Replaces the document (UTF-8)")
            .widget("colortextedit", "GetText", "int,buf", 2, 2, "int", "Copies the document into a caller buffer; returns its length")
            .widget("colortextedit", "IsEmpty", "int", 1, 1, "int", "Whether the document is empty")
            .widget("colortextedit", "GetLineCount", "int", 1, 1, "int", "Number of lines in the document")
            .widget("colortextedit", "GetLineText", "int,int,buf", 3, 3, "int", "Copies one line into a caller buffer; returns its length")
            .widget("colortextedit",
                    "GetSectionText",
                    "int,int,int,int,int,buf",
                    6,
                    6,
                    "int",
                    "Copies a text section (start line/index .. end line/index) into a caller buffer")
            .widget("colortextedit", "GetLanguageNames", "buf", 1, 1, "int", "Newline-separated names of the built-in languages")
            .widget("colortextedit", "SetLanguage", "int,str", 2, 2, "int", "Selects a language by name; returns 1 when found")
            .widget("colortextedit", "SetLanguageByExtension", "int,str", 2, 2, "int", "Selects a language by file extension; returns 1 when found")
            .widget("colortextedit", "GetLanguageName", "int,buf", 2, 2, "int", "Name of the editor's current language")
            .widget("colortextedit", "GetPaletteColorCount", "", 0, 0, "int", "Number of palette entries")
            .widget("colortextedit", "SetDarkPalette", "int", 1, 1, "void", "Applies the dark palette")
            .widget("colortextedit", "SetLightPalette", "int", 1, 1, "void", "Applies the light palette")
            .widget("colortextedit", "SetPaletteColor", "int,int,int", 3, 3, "void", "Overrides one palette entry (0xRRGGBBAA)")
            .widget("colortextedit", "GetPaletteColor", "int,int", 2, 2, "int", "Reads one palette entry (0xRRGGBBAA)")
            .widget("colortextedit", "SetInsertSpacesOnTabs", "int,int", 2, 2, "void", "Sets the flag; toggles spaces instead of tab characters")
            .widget("colortextedit", "IsInsertSpacesOnTabs", "int", 1, 1, "int", "Reads the flag; toggles spaces instead of tab characters")
            .widget("colortextedit", "SetWordWrapEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles word wrap")
            .widget("colortextedit", "IsWordWrapEnabled", "int", 1, 1, "int", "Reads the flag; toggles word wrap")
            .widget("colortextedit", "SetReadOnlyEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles read-only mode")
            .widget("colortextedit", "IsReadOnlyEnabled", "int", 1, 1, "int", "Reads the flag; toggles read-only mode")
            .widget("colortextedit", "SetCaretsVisible", "int,int", 2, 2, "void", "Sets the flag; toggles caret rendering")
            .widget("colortextedit", "IsCaretsVisible", "int", 1, 1, "int", "Reads the flag; toggles caret rendering")
            .widget("colortextedit", "SetAutoIndentEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles auto-indent")
            .widget("colortextedit", "IsAutoIndentEnabled", "int", 1, 1, "int", "Reads the flag; toggles auto-indent")
            .widget("colortextedit", "SetShowWhitespacesEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles whitespace rendering")
            .widget("colortextedit", "IsShowWhitespacesEnabled", "int", 1, 1, "int", "Reads the flag; toggles whitespace rendering")
            .widget("colortextedit", "SetShowLineNumbersEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles line numbers")
            .widget("colortextedit", "IsShowLineNumbersEnabled", "int", 1, 1, "int", "Reads the flag; toggles line numbers")
            .widget("colortextedit", "SetShowMiniMapEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles the minimap")
            .widget("colortextedit", "IsShowMiniMapEnabled", "int", 1, 1, "int", "Reads the flag; toggles the minimap")
            .widget(
                "colortextedit", "SetShowCurrentLineHighlightEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles the current line highlight")
            .widget("colortextedit", "IsShowCurrentLineHighlightEnabled", "int", 1, 1, "int", "Reads the flag; toggles the current line highlight")
            .widget("colortextedit", "SetShowMatchingBrackets", "int,int", 2, 2, "void", "Sets the flag; toggles matching bracket highlights")
            .widget("colortextedit", "IsShowingMatchingBrackets", "int", 1, 1, "int", "Reads the flag; toggles matching bracket highlights")
            .widget("colortextedit", "SetShowCodeBlockLines", "int,int", 2, 2, "void", "Sets the flag; toggles code block background lines")
            .widget("colortextedit", "IsShowingCodeBlockLines", "int", 1, 1, "int", "Reads the flag; toggles code block background lines")
            .widget("colortextedit", "SetCompletePairedGlyphs", "int,int", 2, 2, "void", "Sets the flag; toggles automatic closing of paired glyphs")
            .widget("colortextedit", "IsCompletingPairedGlyphs", "int", 1, 1, "int", "Reads the flag; toggles automatic closing of paired glyphs")
            .widget("colortextedit", "SetLineFoldingEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles line folding")
            .widget("colortextedit", "IsLineFoldingEnabled", "int", 1, 1, "int", "Reads the flag; toggles line folding")
            .widget("colortextedit", "SetOverwriteEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles overwrite mode")
            .widget("colortextedit", "IsOverwriteEnabled", "int", 1, 1, "int", "Reads the flag; toggles overwrite mode")
            .widget("colortextedit", "SetSmoothScrollingEnabled", "int,int", 2, 2, "void", "Sets the flag; toggles smooth scrolling")
            .widget("colortextedit", "IsSmoothScrollingEnabled", "int", 1, 1, "int", "Reads the flag; toggles smooth scrolling")
            .widget("colortextedit", "SetTabSize", "int,int", 2, 2, "void", "Tab width in spaces")
            .widget("colortextedit", "GetTabSize", "int", 1, 1, "int", "Tab width in spaces")
            .widget("colortextedit", "SetLineSpacing", "int,float", 2, 2, "void", "Line spacing multiplier")
            .widget("colortextedit", "GetLineSpacing", "int,float", 2, 2, "void", "Reads the line spacing multiplier through an in/out pointer")
            .widget("colortextedit", "CanUndo", "int", 1, 1, "int", "Whether an undo step is available")
            .widget("colortextedit", "CanRedo", "int", 1, 1, "int", "Whether a redo step is available")
            .widget("colortextedit", "Undo", "int", 1, 1, "void", "Undoes the last transaction")
            .widget("colortextedit", "Redo", "int", 1, 1, "void", "Redoes the last undone transaction")
            .widget("colortextedit", "Cut", "int", 1, 1, "void", "Cuts the selection to the host clipboard")
            .widget("colortextedit", "Copy", "int", 1, 1, "void", "Copies the selection to the host clipboard")
            .widget("colortextedit", "Paste", "int", 1, 1, "void", "Pastes from the host clipboard")
            .widget("colortextedit", "SelectAll", "int", 1, 1, "void", "Selects the whole document")
            .widget("colortextedit", "ClearCursors", "int", 1, 1, "void", "Removes all secondary cursors and selections")
            .widget("colortextedit", "SetCursor", "int,int,int", 3, 3, "void", "Sets the cursor to (line, index)")
            .widget("colortextedit", "GetCursorPosition", "int,int,int", 3, 3, "void", "Reads the cursor position through in/out pointers")
            .widget("colortextedit",
                    "ScrollToLine",
                    "int,int,int",
                    3,
                    3,
                    "void",
                    "Scrolls to a line with a vertical alignment (0 top, 1 middle, 2 bottom)")
            .widget("colortextedit", "AddMarker", "int,int,int,int,str,str", 6, 6, "void", "Adds a line/selection marker with colours and tooltips")
            .widget("colortextedit", "ClearMarkers", "int", 1, 1, "void", "Removes all markers")
            .widget("colortextedit", "AddSquiggle", "int,int,int,int,int,int,int,str,int", 9, 9, "void", "Adds a squiggle over a text range")
            .widget("colortextedit", "ClearSquiggles", "int", 1, 1, "void", "Removes all squiggles")
            .widget("colortextedit", "GetChangeCount", "int", 1, 1, "int", "Monotonic document change counter");
        return m.json();
    }();
    return manifest.c_str();
}

const distimgui_plugin_export kExport = {
    sizeof(distimgui_plugin_export),
    DISTIMGUI_PLUGIN_ISOLATION_C_ABI,
    5u,
    5u,
    "colortextedit",
    "ImGuiColorTextEdit isolated widget",
    "1.93.1",
#if defined(__clang__)
    "clang " __clang_version__,
#elif defined(__GNUC__)
    "gcc " __VERSION__,
#else
    "unknown",
#endif
    &PluginInit,
    &PluginShutdown,
    nullptr,
    &PluginManifest,
};
}  // namespace

extern "C" DISTIMGUI_PLUGIN_API const distimgui_plugin_export* distimgui_plugin_export_v1(void)
{
    return &kExport;
}
#endif  // DISTIMGUICT_DIRECT
