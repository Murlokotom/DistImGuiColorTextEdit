// Host side of the ImGuiColorTextEdit plugin test. The same source is built in each enabled plugin
// mode: STATIC/SHARED call the linked plugin directly, IPLUGIN loads the isolated DLL and goes
// through the UI tunnel.

#include "distimgui_colortextedit/colortextedit.hpp"

#include "imgui.h"

#if defined(DISTIMGUICOLORTEXTEDIT_STATIC) || defined(DISTIMGUICOLORTEXTEDIT_SHARED)
#define CT_TEST_DIRECT 1
#endif

#include "dist/distimgui_renderer_null.h"
#include "tunnel/distimgui_tunnel.h"
#if !defined(CT_TEST_DIRECT)
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#include "sdk/distimgui_manifest.hpp"
#include "tunnel/distimgui_tunnel.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
int g_failures = 0;

#define CHECK(condition, what)                                                   \
    do                                                                           \
    {                                                                            \
        if (!(condition))                                                        \
        {                                                                        \
            std::fprintf(stderr, "FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

const char* kSample = "#include <cstdio>\n\nint main()\n{\n    std::puts(\"hello editor\");\n    return 0;\n}\n";

uint32_t HashGeometry(ImDrawData* draw_data)
{
    uint32_t hash = 2166136261u;
    const int lists = draw_data->CmdLists.Size;
    hash = (hash ^ static_cast<uint32_t>(lists)) * 16777619u;
    for (int list_index = 0; list_index < lists; list_index++)
    {
        const ImDrawList* list = draw_data->CmdLists[list_index];
        for (int vertex_index = 0; vertex_index < list->VtxBuffer.Size; vertex_index++)
        {
            const ImDrawVert& vertex = list->VtxBuffer[vertex_index];
            const float values[4] = {vertex.pos.x, vertex.pos.y, vertex.uv.x, vertex.uv.y};
            const unsigned char* bytes = reinterpret_cast<const unsigned char*>(values);
            for (size_t i = 0; i < sizeof(values); i++)
            {
                hash = (hash ^ bytes[i]) * 16777619u;
            }
            hash = (hash ^ vertex.col) * 16777619u;
        }
        for (int index_index = 0; index_index < list->IdxBuffer.Size; index_index++)
        {
            hash = (hash ^ static_cast<uint16_t>(list->IdxBuffer[index_index])) * 16777619u;
        }
        for (int command_index = 0; command_index < list->CmdBuffer.Size; command_index++)
        {
            hash = (hash ^ list->CmdBuffer[command_index].ElemCount) * 16777619u;
        }
    }
    return hash;
}

struct FrameResult
{
    ImDrawData* draw_data = nullptr;
    uint32_t hash = 0;
    bool changed = false;
    int vertices = 0;
    int textures = 0;
};

// One host frame: window, ShowEditor at the cursor, null render, hash.
FrameResult RunFrame(int editor, float editor_width, float editor_height)
{
    distimgui_null_new_frame();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(420.0f, 320.0f), ImGuiCond_Always);
    ImGui::NewFrame();
    ImGui::Begin("editor host");
    FrameResult result;
    result.changed = ImGuiColorTextEdit::ShowEditor(editor, "source", ImVec2(editor_width, editor_height));
    ImGui::End();
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    distimgui_null_render_draw_data(draw_data);
#if !defined(CT_TEST_DIRECT)
    distimgui_host_services_poll();
#endif
    result.draw_data = draw_data;
    result.hash = HashGeometry(draw_data);
    result.vertices = draw_data->TotalVtxCount;
    result.textures = draw_data->Textures != nullptr ? draw_data->Textures->Size : 0;
    return result;
}
}  // namespace

int main(int argc, char** argv)
{
#if !defined(CT_TEST_DIRECT)
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: editor_smoke_test <path-to-plugin>\n");
        return 2;
    }
#else
    (void)argc;
    (void)argv;
#endif

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640.0f, 480.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    io.AddMousePosEvent(-3.402823466e+38F, -3.402823466e+38F);
    distimgui_null_init();

#if defined(CT_TEST_DIRECT)
    CHECK(ImGuiColorTextEdit::Available(), "direct plugin is available");
    CHECK(ImGuiColorTextEdit::Initialize(), "direct plugin initialize registers the tunnel table");
    {
        char buffer[256] = {};
        distimgui_arg arg = {};
        arg.kind = DISTIMGUI_ARG_BUF;
        arg.value = buffer;
        arg.capacity = sizeof(buffer);
        int result = 0;
        CHECK(distimgui_tunnel_dispatch("colortextedit", "GetLanguageNames", &arg, 1u, &result) == DISTIMGUI_CALL_OK &&
                  std::strstr(buffer, "C++") != nullptr,
              "direct Initialize registers the colortextedit tunnel table");
    }
#else
    distimgui_render_caps caps = {};
    CHECK(distimgui_renderer_caps(&caps) == 0, "null renderer reports its caps");
    distimgui_host_services_set_render_caps(&caps);
    const distimgui_host_services* services = distimgui_host_services_instance();

    // 1. Open the plugin: identity, manifest, service range.
    distimgui_plugin_handle* plugin = distimgui_loader_plugin_open(argv[1]);
    CHECK(plugin != nullptr, distimgui_loader_error());
    if (plugin == nullptr)
    {
        std::fprintf(stderr, "cannot open %s: %s\n", argv[1], distimgui_loader_error());
        return 1;
    }
    const distimgui_plugin_info* info = distimgui_loader_plugin_info(plugin);
    CHECK(info != nullptr && std::strcmp(info->module_id, "colortextedit") == 0, "module id from the descriptor");
    CHECK(info != nullptr && info->compiler != nullptr && info->compiler[0] != '\0', "compiler is reported");
    std::printf(
        "plugin: %s %s (%s), services %u..%u\n", info->module_id, info->module_version, info->compiler, info->services_min, info->services_max);

    const char* manifest_text = distimgui_loader_plugin_manifest(plugin);
    distimgui::manifest::Document document;
    std::string parse_error;
    CHECK(distimgui::manifest::parse(manifest_text, document, &parse_error), parse_error.c_str());
    CHECK(document.module_id == "colortextedit", "manifest module id");
    CHECK(document.services_min == 5 && document.services_max == 5, "manifest service range");
    CHECK(document.find("colortextedit", "ShowEditor") != nullptr, "manifest lists ShowEditor");
    CHECK(document.find("colortextedit", "SetText") != nullptr, "manifest lists SetText");
    CHECK(document.find("colortextedit", "GetText") != nullptr, "manifest lists GetText");
    std::printf(
        "manifest: %u bytes, %u widgets\n", static_cast<unsigned>(std::strlen(manifest_text)), static_cast<unsigned>(document.widgets.size()));

    // 2. A host services table older than version 4 is refused with a clear reason.
    distimgui_host_services old_services = *services;
    old_services.version = 3u;
    const char* reason = nullptr;
    int32_t code = distimgui_loader_plugin_init(plugin, &old_services, &reason);
    CHECK(code == DISTIMGUI_PLUGIN_UNSUPPORTED, "plugin refuses host services v3");
    CHECK(reason != nullptr && std::strstr(reason, "services") != nullptr, "the refusal names the missing services");
    std::printf("refused v3 as expected: %s\n", reason != nullptr ? reason : "(no reason)");

    // 3. Initialise in the real host context.
    reason = nullptr;
    code = distimgui_loader_plugin_init(plugin, services, &reason);
    CHECK(code == DISTIMGUI_PLUGIN_OK, reason != nullptr && reason[0] != '\0' ? reason : "plugin init");
    if (code != DISTIMGUI_PLUGIN_OK)
    {
        return 1;
    }
    CHECK(ImGuiColorTextEdit::Available(), "isolated plugin is loaded and available");
    CHECK(ImGuiColorTextEdit::Initialize(), "isolated plugin initialize succeeds");
#endif

    // 4. Create an editor and use the ImGui-like free functions.
    const int editor = ImGuiColorTextEdit::CreateEditor();
    CHECK(editor >= 1, "CreateEditor returns a handle");
    CHECK(ImGuiColorTextEdit::IsEmpty(editor), "a new editor is empty");
    CHECK(ImGuiColorTextEdit::GetPaletteColorCount() > 20, "palette colour count");

    const std::vector<std::string> languages = ImGuiColorTextEdit::GetLanguageNames();
    CHECK(std::find(languages.begin(), languages.end(), std::string("C++")) != languages.end(), "C++ language is listed");
    std::printf("languages: %u (C++ present)\n", static_cast<unsigned>(languages.size()));

    ImGuiColorTextEdit::SetText(editor, kSample);
    CHECK(ImGuiColorTextEdit::GetText(editor) == kSample, "text round-trip");
    CHECK(ImGuiColorTextEdit::GetLineCount(editor) == 8, "line count");
    CHECK(ImGuiColorTextEdit::GetLineText(editor, 2) == "int main()", "line text");
    CHECK(ImGuiColorTextEdit::GetSectionText(editor, 0, 0, 0, 8) == "#include", "section text");
    CHECK(!ImGuiColorTextEdit::IsEmpty(editor), "editor is not empty after SetText");

    CHECK(ImGuiColorTextEdit::SetLanguage(editor, "C++"), "SetLanguage C++");
    CHECK(ImGuiColorTextEdit::GetLanguageName(editor) == "C++", "language name");
    CHECK(!ImGuiColorTextEdit::SetLanguage(editor, "NoSuchLanguage"), "unknown language is refused");
    CHECK(ImGuiColorTextEdit::GetLanguageName(editor) == "C++", "unknown language keeps the old one");

    ImGuiColorTextEdit::SetTabSize(editor, 2);
    CHECK(ImGuiColorTextEdit::GetTabSize(editor) == 2, "tab size");
    ImGuiColorTextEdit::SetReadOnlyEnabled(editor, true);
    CHECK(ImGuiColorTextEdit::IsReadOnlyEnabled(editor), "read-only on");
    ImGuiColorTextEdit::SetReadOnlyEnabled(editor, false);
    CHECK(!ImGuiColorTextEdit::IsReadOnlyEnabled(editor), "read-only off");
    ImGuiColorTextEdit::SetLineSpacing(editor, 1.25f);
    CHECK(std::abs(ImGuiColorTextEdit::GetLineSpacing(editor) - 1.25f) < 0.001f, "line spacing");
    ImGuiColorTextEdit::SetDarkPalette(editor);
    const uint32_t background = ImGuiColorTextEdit::GetPaletteColor(editor, 10);
    ImGuiColorTextEdit::SetPaletteColor(editor, 10, 0x112233FFu);
    CHECK(ImGuiColorTextEdit::GetPaletteColor(editor, 10) == 0x112233FFu, "palette colour override");
    ImGuiColorTextEdit::SetPaletteColor(editor, 10, background);
    ImGuiColorTextEdit::SetShowLineNumbersEnabled(editor, true);
    CHECK(ImGuiColorTextEdit::IsShowLineNumbersEnabled(editor), "line numbers");
    ImGuiColorTextEdit::SetLineFoldingEnabled(editor, false);
    CHECK(!ImGuiColorTextEdit::IsLineFoldingEnabled(editor), "line folding");

    ImGuiColorTextEdit::AddMarker(editor, 2, 0xFFFFFFFFu, 0x40FF40FFu, "line", "tooltip");
    ImGuiColorTextEdit::ClearMarkers(editor);
    ImGuiColorTextEdit::AddSquiggle(editor, 2, 4, 2, 8, 1, 0xFF4040FFu, "squiggle", 0);
    ImGuiColorTextEdit::ClearSquiggles(editor);
    const int changes_before = ImGuiColorTextEdit::GetChangeCount(editor);
    CHECK(changes_before >= 1, "SetText bumped the change counter");

    // 5. Render: the editor draws into the host draw list through the UI tunnel.
    FrameResult frame;
    for (int i = 0; i < 4; i++)
    {
        frame = RunFrame(editor, 380.0f, 260.0f);
    }
    std::printf("editor frame: hash %08x, vertices %d, textures %d\n", frame.hash, frame.vertices, frame.textures);
    CHECK(frame.vertices > 200, "the editor draws a substantial mesh");
    CHECK(frame.textures >= 1, "the plugin's font atlas is a host texture");
    CHECK(frame.hash != 0u, "geometry hash");
    const uint32_t settled_hash = frame.hash;
    const int settled_vertices = frame.vertices;
    const int settled_textures = frame.textures;

    // 6. Input: click into the text area, type characters and press Enter.
    ImGui::GetIO().AddMousePosEvent(120.0f, 120.0f);
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    RunFrame(editor, 380.0f, 260.0f);
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    RunFrame(editor, 380.0f, 260.0f);
    ImGui::GetIO().AddInputCharactersUTF8("XY");
    const int changes_typing = ImGuiColorTextEdit::GetChangeCount(editor);
    frame = RunFrame(editor, 380.0f, 260.0f);
    const std::string after_typing = ImGuiColorTextEdit::GetText(editor);
    std::printf("typing: changed %d, change counter %d -> %d, length %u\n",
                frame.changed ? 1 : 0,
                changes_typing,
                ImGuiColorTextEdit::GetChangeCount(editor),
                static_cast<unsigned>(after_typing.size()));
    CHECK(frame.changed, "ShowEditor reports the document change");
    CHECK(ImGuiColorTextEdit::GetChangeCount(editor) > changes_typing, "the change callback fired");
    CHECK(after_typing.find("XY") != std::string::npos, "typed characters reached the document");

    // Enter is a key event, not a character.
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
    RunFrame(editor, 380.0f, 260.0f);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
    RunFrame(editor, 380.0f, 260.0f);
    CHECK(ImGuiColorTextEdit::GetLineCount(editor) > 8, "Enter added a line");
    CHECK(ImGuiColorTextEdit::GetText(editor) != after_typing, "Enter changed the text");

    // The drawing changed with the text, and stays stable afterwards.
    const FrameResult changed_frame = RunFrame(editor, 380.0f, 260.0f);
    const FrameResult stable_frame = RunFrame(editor, 380.0f, 260.0f);
    CHECK(changed_frame.hash != settled_hash, "the frame changed after editing");
    CHECK(changed_frame.hash == stable_frame.hash, "the frame is stable when nothing changes");

    // Undo through the wrapper: the editor returns to the original text.
    ImGuiColorTextEdit::Undo(editor);
    ImGuiColorTextEdit::Undo(editor);
    ImGuiColorTextEdit::Undo(editor);
    ImGuiColorTextEdit::Undo(editor);
    const std::string after_undo = ImGuiColorTextEdit::GetText(editor);
    const int final_changes = ImGuiColorTextEdit::GetChangeCount(editor);
    std::printf("after undo: %u bytes\n", static_cast<unsigned>(after_undo.size()));
    CHECK(after_undo.find("XY") == std::string::npos, "Undo removed the typed text");

    // 7. A second editor has its own context and text.
    const int second = ImGuiColorTextEdit::CreateEditor();
    CHECK(second >= 1 && second != editor, "second editor handle");
    ImGuiColorTextEdit::SetText(second, "second\n");
    CHECK(ImGuiColorTextEdit::GetText(second) == "second\n", "second editor text");
    CHECK(ImGuiColorTextEdit::GetText(editor) != "second\n", "editors do not share state");
    ImGuiColorTextEdit::DestroyEditor(second);
    CHECK(!ImGuiColorTextEdit::ShowEditor(second), "destroyed editor handle is refused");

    ImGuiColorTextEdit::DestroyEditor(editor);

    // 8. Shut down; the host keeps rendering its own UI.
#if defined(CT_TEST_DIRECT)
    ImGuiColorTextEdit::Shutdown();
#else
    distimgui_loader_plugin_shutdown(plugin);
#endif
    for (int i = 0; i < 2; i++)
    {
        distimgui_null_new_frame();
        ImGui::NewFrame();
        ImGui::Begin("after");
        ImGui::TextUnformatted("host still alive");
        ImGui::End();
        ImGui::Render();
        distimgui_null_render_draw_data(ImGui::GetDrawData());
#if !defined(CT_TEST_DIRECT)
        distimgui_host_services_poll();
#endif
    }
#if !defined(CT_TEST_DIRECT)
    distimgui_loader_plugin_close(plugin);
    distimgui_host_services_reset();
#endif
    distimgui_null_shutdown();
    ImGui::DestroyContext();
    std::printf("PARITY_HASH %08x\n", settled_hash);
    std::printf("PARITY_SIGNATURE vertices=%d textures=%d text_bytes=%u changes=%d\n",
                settled_vertices,
                settled_textures,
                static_cast<unsigned>(after_undo.size()),
                final_changes);

    if (g_failures != 0)
    {
        std::fprintf(stderr, "editor smoke: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("editor smoke: ok\n");
    return 0;
}
