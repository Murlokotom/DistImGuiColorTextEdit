// ImGuiColorTextEdit as an isolated distimgui widget plugin (host services version 4).
//
// The unmodified upstream sources (third_party/ImGuiColorTextEdit) are compiled into this plugin
// together with a private, hidden copy of Dear ImGui. The plugin never imports Dear ImGui or
// distimgui from the host: it owns its context, its font atlas, its heap (static libstdc++), and it
// talks to the host only through the C services table (input snapshot, texture creation, mesh
// submission, clipboard).
//
// The tunnel module "colortextedit" exposes free functions instead of the editor's classes; every
// editor instance lives inside the plugin behind an integer handle.

#include "imgui.h"
#include "imgui_internal.h"

#include "TextEditor.h"
#include "host/distimgui_host.h"
#include "host/distimgui_plugin.h"
#include "sdk/distimgui_sdk.hpp"
#include "tunnel/distimgui_tunnel.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace
{
const distimgui_host_services* g_host = nullptr;
std::string g_clipboard;

struct EditorInstance
{
    ImGuiContext* context = nullptr;
    TextEditor* editor = nullptr;
    int32_t changes = 0;
    int32_t last_keys[DISTIMGUI_INPUT_KEY_COUNT] = {};
    int32_t last_focused = -1;
    int32_t last_has_mouse = -1;
    float last_mouse_x = 0.0f;
    float last_mouse_y = 0.0f;
    int32_t last_buttons[3] = {-1, -1, -1};
};

struct PluginState
{
    const distimgui_host_services* host = nullptr;
    std::vector<EditorInstance*> editors;  // handle = index + 1
};

PluginState* g_state = nullptr;

/* ------------------------------------------------------------------ clipboard callbacks */

const char* ClipboardGet(ImGuiContext* /*ctx*/)
{
    if (g_host == nullptr || g_host->io_get_clipboard == nullptr)
    {
        return "";
    }
    const uint32_t length = g_host->io_get_clipboard(g_host->user, nullptr, 0);
    g_clipboard.resize(static_cast<std::size_t>(length) + 1u);
    if (length != 0u)
    {
        g_host->io_get_clipboard(g_host->user, &g_clipboard[0], length + 1u);
    }
    g_clipboard.resize(static_cast<std::size_t>(length));
    return g_clipboard.c_str();
}

void ClipboardSet(ImGuiContext* /*ctx*/, const char* text)
{
    if (g_host != nullptr && g_host->io_set_clipboard != nullptr)
    {
        g_host->io_set_clipboard(g_host->user, text != nullptr ? text : "");
    }
}

/* ------------------------------------------------------------------ editor instances */

EditorInstance* MakeInstance()
{
    EditorInstance* instance = new EditorInstance();
    instance->context = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    platform_io.Platform_GetClipboardTextFn = &ClipboardGet;
    platform_io.Platform_SetClipboardTextFn = &ClipboardSet;
    io.Fonts->AddFontDefault();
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
    if (instance->context != nullptr)
    {
        ImGui::SetCurrentContext(instance->context);
        if (g_host != nullptr && g_host->texture_destroy != nullptr)
        {
            // Release every host texture the private context still owns (the font atlas).
            for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
            {
                if (tex != nullptr && tex->Status != ImTextureStatus_Destroyed && tex->TexID != ImTextureID_Invalid)
                {
                    g_host->texture_destroy(g_host->user, static_cast<distimgui_texture_id>(tex->TexID));
                    tex->SetTexID(ImTextureID_Invalid);
                    tex->SetStatus(ImTextureStatus_Destroyed);
                }
            }
        }
        delete instance->editor;
        instance->editor = nullptr;
        ImGui::DestroyContext(instance->context);
        instance->context = nullptr;
    }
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

/* ------------------------------------------------------------------ textures and drawing */

void SyncTextures(EditorInstance* instance)
{
    (void)instance;
    const distimgui_host_services* host = g_host;
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    for (ImTextureData* tex : platform_io.Textures)
    {
        if (tex == nullptr)
        {
            continue;
        }
        if (tex->Status == ImTextureStatus_WantCreate)
        {
            distimgui_texture_desc desc = {};
            desc.struct_size = sizeof(desc);
            desc.width = static_cast<uint32_t>(tex->Width);
            desc.height = static_cast<uint32_t>(tex->Height);
            desc.format = tex->Format == ImTextureFormat_Alpha8 ? DISTIMGUI_TEXTURE_ALPHA8 : DISTIMGUI_TEXTURE_RGBA32;
            desc.pixels = tex->Pixels;
            desc.pixels_size = static_cast<uint32_t>(tex->GetSizeInBytes());
            distimgui_texture_id id = 0;
            if (host->texture_create(host->user, &desc, &id) == 0 && id != 0)
            {
                tex->SetTexID(static_cast<ImTextureID>(id));
                tex->SetStatus(ImTextureStatus_OK);
            }
        }
        else if (tex->Status == ImTextureStatus_WantUpdates)
        {
            if (tex->TexID != ImTextureID_Invalid)
            {
                host->texture_update(
                    host->user, static_cast<distimgui_texture_id>(tex->TexID), tex->Pixels, static_cast<uint32_t>(tex->GetSizeInBytes()));
            }
            tex->SetStatus(ImTextureStatus_OK);
        }
        else if (tex->Status == ImTextureStatus_WantDestroy)
        {
            if (tex->TexID != ImTextureID_Invalid)
            {
                host->texture_destroy(host->user, static_cast<distimgui_texture_id>(tex->TexID));
                tex->SetTexID(ImTextureID_Invalid);
            }
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

void SubmitDrawData(EditorInstance* instance)
{
    (void)instance;
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (draw_data == nullptr || !draw_data->Valid)
    {
        return;
    }
    static_assert(sizeof(ImDrawVert) == sizeof(distimgui_mesh_vertex), "mesh vertex layout must match ImDrawVert");
    static_assert(offsetof(ImDrawVert, pos) == offsetof(distimgui_mesh_vertex, pos), "mesh vertex pos offset");
    static_assert(offsetof(ImDrawVert, uv) == offsetof(distimgui_mesh_vertex, uv), "mesh vertex uv offset");
    static_assert(offsetof(ImDrawVert, col) == offsetof(distimgui_mesh_vertex, color), "mesh vertex colour offset");
    static_assert(sizeof(ImDrawIdx) == 2, "the editor submits 16-bit indices");

    std::vector<uint32_t> indices;
    const distimgui_host_services* host = g_host;
    for (int list_index = 0; list_index < draw_data->CmdLists.Size; list_index++)
    {
        ImDrawList* list = draw_data->CmdLists[list_index];
        if (list == nullptr)
        {
            continue;
        }
        for (int cmd_index = 0; cmd_index < list->CmdBuffer.Size; cmd_index++)
        {
            const ImDrawCmd& cmd = list->CmdBuffer[cmd_index];
            if (cmd.UserCallback != nullptr || cmd.ElemCount == 0)
            {
                continue;
            }
            const ImDrawIdx* idx = list->IdxBuffer.Data + cmd.IdxOffset;
            indices.resize(cmd.ElemCount);
            uint32_t max_index = 0;
            for (unsigned int i = 0; i < cmd.ElemCount; i++)
            {
                indices[i] = static_cast<uint32_t>(idx[i]);
                if (indices[i] > max_index)
                {
                    max_index = indices[i];
                }
            }
            const uint32_t vertex_count = max_index + 1u;
            const distimgui_mesh_vertex* verts = reinterpret_cast<const distimgui_mesh_vertex*>(list->VtxBuffer.Data + cmd.VtxOffset);
            const float clip[4] = {cmd.ClipRect.x, cmd.ClipRect.y, cmd.ClipRect.z, cmd.ClipRect.w};
            const distimgui_texture_id texture = static_cast<distimgui_texture_id>(cmd.GetTexID());
            host->draw_mesh(host->user, verts, vertex_count, indices.data(), cmd.ElemCount, texture, clip);
        }
    }
}

/* ------------------------------------------------------------------ rendering one editor */

int32_t
RenderEditor(EditorInstance* instance, const char* title, float width, float height, int32_t child_flags, int32_t window_flags, int32_t* changed_out)
{
    const distimgui_host_services* host = g_host;
    ImGui::SetCurrentContext(instance->context);

    distimgui_input_state in;
    std::memset(&in, 0, sizeof(in));
    in.struct_size = sizeof(in);
    host->io_get_state(host->user, &in);

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(in.display_size[0] > 0.0f ? in.display_size[0] : 1280.0f, in.display_size[1] > 0.0f ? in.display_size[1] : 720.0f);
    io.DisplayFramebufferScale =
        ImVec2(in.framebuffer_scale[0] > 0.0f ? in.framebuffer_scale[0] : 1.0f, in.framebuffer_scale[1] > 0.0f ? in.framebuffer_scale[1] : 1.0f);
    io.DeltaTime = in.delta_time > 0.0f ? in.delta_time : 1.0f / 60.0f;
    io.ConfigMacOSXBehaviors = in.config_macosx_behaviors != 0;

    // Only submit events when the host's state changed: unsigned repeated mouse-position events
    // would make Dear ImGui's input trickling defer keyboard text to the next frame.
    if (in.has_mouse != instance->last_has_mouse ||
        (in.has_mouse != 0 && (in.mouse_x != instance->last_mouse_x || in.mouse_y != instance->last_mouse_y)))
    {
        instance->last_has_mouse = in.has_mouse;
        instance->last_mouse_x = in.mouse_x;
        instance->last_mouse_y = in.mouse_y;
        if (in.has_mouse != 0)
        {
            io.AddMousePosEvent(in.mouse_x, in.mouse_y);
        }
        else
        {
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        }
    }
    for (int button = 0; button < 3; button++)
    {
        if (in.mouse_down[button] != instance->last_buttons[button])
        {
            instance->last_buttons[button] = in.mouse_down[button];
            io.AddMouseButtonEvent(button, in.mouse_down[button] != 0);
        }
    }
    if (in.mouse_wheel != 0.0f || in.mouse_wheel_h != 0.0f)
    {
        io.AddMouseWheelEvent(in.mouse_wheel_h, in.mouse_wheel);
    }
    for (uint32_t i = 0; i < DISTIMGUI_INPUT_KEY_COUNT; i++)
    {
        if (in.key_down[i] == instance->last_keys[i])
        {
            continue;
        }
        instance->last_keys[i] = in.key_down[i];
        const int key = static_cast<int>(DISTIMGUI_INPUT_KEY_BASE + i);
        if (key >= ImGuiKey_NamedKey_BEGIN && key < ImGuiKey_NamedKey_END && !ImGui::IsAliasKey(static_cast<ImGuiKey>(key)))
        {
            io.AddKeyEvent(static_cast<ImGuiKey>(key), in.key_down[i] != 0);
        }
    }
    if (in.focused != instance->last_focused)
    {
        io.AddFocusEvent(in.focused != 0);
        instance->last_focused = in.focused;
    }
    if (in.text_length != 0u)
    {
        in.text[sizeof(in.text) - 1] = '\0';
        io.AddInputCharactersUTF8(in.text);
    }

    ImGui::NewFrame();

    float cursor_x = 0.0f;
    float cursor_y = 0.0f;
    host->get_cursor_screen_pos(host->user, &cursor_x, &cursor_y);
    float editor_width = width;
    float editor_height = height;
    if (editor_width <= 0.0f || editor_height <= 0.0f)
    {
        float available_width = 0.0f;
        float available_height = 0.0f;
        host->get_content_region_avail(host->user, &available_width, &available_height);
        if (editor_width <= 0.0f)
        {
            editor_width = available_width;
        }
        if (editor_height <= 0.0f)
        {
            editor_height = available_height;
        }
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const ImGuiWindowFlags host_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    const bool host_open = ImGui::Begin("##distimgui_colortextedit_host", nullptr, host_flags);
    bool changed = false;
    if (host_open)
    {
        ImGui::SetCursorScreenPos(ImVec2(cursor_x, cursor_y));
        changed = instance->editor->Render(
            title, ImVec2(editor_width, editor_height), static_cast<ImGuiChildFlags>(child_flags), static_cast<ImGuiWindowFlags>(window_flags));
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    ImGui::Render();

    SyncTextures(instance);
    SubmitDrawData(instance);
    if (changed_out != nullptr)
    {
        *changed_out = changed ? 1 : 0;
    }
    return 0;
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
    ImGui::SetCurrentContext(instance->context);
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
    ImGui::SetCurrentContext(instance->context);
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
    ImGui::SetCurrentContext(instance->context);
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
    ImGui::SetCurrentContext(instance->context);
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
    ImGui::SetCurrentContext(instance->context);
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
    ImGui::SetCurrentContext(instance->context);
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
    ImGui::SetCurrentContext(instance->context);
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
        ImGui::SetCurrentContext(instance->context);                              \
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
        ImGui::SetCurrentContext(instance->context);                              \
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
    ImGui::SetCurrentContext(instance->context);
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
    if (host->version < 4u || host->struct_size < sizeof(distimgui_host_services) || host->io_get_state == nullptr ||
        host->io_get_clipboard == nullptr || host->io_set_clipboard == nullptr || host->draw_mesh == nullptr || host->texture_create == nullptr ||
        host->texture_update == nullptr || host->texture_destroy == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services version 4 (input state, clipboard, mesh drawing) are required";
        }
        return DISTIMGUI_PLUGIN_UNSUPPORTED;
    }
    distimgui_render_caps caps = {};
    caps.struct_size = sizeof(caps);
    host->get_render_caps(host->user, &caps);
    if ((caps.pixel_formats & DISTIMGUI_TEXTURE_RGBA32) == 0u)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "RGBA32 textures are not supported by this host's renderer";
        }
        return DISTIMGUI_PLUGIN_UNSUPPORTED;
    }

    PluginState* state = new PluginState();
    state->host = host;
    g_host = host;
    g_state = state;
    if (host->tunnel_register(host->user, "colortextedit", kEntries, static_cast<uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) != 0)
    {
        g_state = nullptr;
        g_host = nullptr;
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
    g_clipboard.clear();
}

const char* PluginManifest()
{
    static const std::string manifest = []()
    {
        distimgui::sdk::Manifest m("colortextedit", "ImGuiColorTextEdit isolated widget", "0.1.0", CompilerName());
        m.services(4, 4)
            .capability("widgets", "true")
            .capability("text_editor", "true")
            .requirement("texture_format", "RGBA32")
            .requirement("host_services", "4")
            .widget("colortextedit", "CreateEditor", "", 0, 0, "int", "Creates an editor inside the plugin; returns its handle (0 on failure)")
            .widget("colortextedit", "DestroyEditor", "int", 1, 1, "void", "Destroys an editor and releases its host textures")
            .widget("colortextedit",
                    "ShowEditor",
                    "int,str,vec2,int,int",
                    1,
                    5,
                    "int",
                    "Shows the editor in the current host window (title, size, child flags, window flags); returns 1 when changed")
            .widget("colortextedit", "SetText", "int,str", 2, 2, "void", "Replaces the document (UTF-8)")
            .widget("colortextedit", "GetText", "int,buf", 2, 2, "int", "Copies the document into a caller buffer; returns its length")
            .widget("colortextedit", "SetLanguage", "int,str", 2, 2, "int", "Selects a language by name; returns 1 when found")
            .widget("colortextedit", "GetLanguageNames", "buf", 1, 1, "int", "Newline-separated names of the built-in languages")
            .widget("colortextedit", "GetLanguageName", "int,buf", 2, 2, "int", "Name of the editor's current language")
            .widget("colortextedit", "SetDarkPalette", "int", 1, 1, "void", "Applies the dark palette")
            .widget("colortextedit", "SetLightPalette", "int", 1, 1, "void", "Applies the light palette")
            .widget("colortextedit", "SetPaletteColor", "int,int,int", 3, 3, "void", "Overrides one palette entry (0xRRGGBBAA)")
            .widget("colortextedit", "SetReadOnlyEnabled", "int,int", 2, 2, "void", "Toggles read-only mode")
            .widget("colortextedit", "SetTabSize", "int,int", 2, 2, "void", "Tab width in spaces")
            .widget("colortextedit", "SetCursor", "int,int,int", 3, 3, "void", "Sets the cursor to (line, index)")
            .widget("colortextedit", "GetCursorPosition", "int,int,int", 3, 3, "void", "Reads the cursor position through in/out pointers")
            .widget("colortextedit", "Undo", "int", 1, 1, "void", "Undoes the last transaction")
            .widget("colortextedit", "Redo", "int", 1, 1, "void", "Redoes the last undone transaction")
            .widget("colortextedit", "Copy", "int", 1, 1, "void", "Copies the selection to the host clipboard")
            .widget("colortextedit", "Paste", "int", 1, 1, "void", "Pastes from the host clipboard")
            .widget("colortextedit", "GetChangeCount", "int", 1, 1, "int", "Monotonic document change counter");
        return m.json();
    }();
    return manifest.c_str();
}

const distimgui_plugin_export kExport = {
    sizeof(distimgui_plugin_export),
    DISTIMGUI_PLUGIN_ISOLATION_C_ABI,
    4u,
    4u,
    "colortextedit",
    "ImGuiColorTextEdit isolated widget",
    "0.1.0",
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
