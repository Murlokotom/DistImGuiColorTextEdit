// Interactive editor demo: the runtime draws the window through the selected backend and the
// editor plugin draws inside it. The same source is built in each enabled plugin mode.

#include "distimgui_colortextedit/colortextedit.hpp"

#include "imgui.h"

#include "dist/distimgui_backend.h"
#include "dist/distimgui_display.h"
#include "dist/distimgui_fonts.h"

#if defined(DISTIMGUICOLORTEXTEDIT_STATIC) || defined(DISTIMGUICOLORTEXTEDIT_SHARED)
#define CT_DEMO_DIRECT 1
#else
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#endif

#include <cstdio>
#include <string>
#include <vector>

namespace
{
int g_editor = 0;
#if !defined(CT_DEMO_DIRECT)
distimgui_plugin_handle* g_plugin = nullptr;
#endif
std::vector<std::string> g_languages;
int g_language_index = 0;
bool g_read_only = false;
bool g_line_numbers = true;
bool g_word_wrap = false;
bool g_dark = true;
int g_last_changes = 0;

const char* kSample = "#include <cstdio>\n"
                      "#include <vector>\n"
                      "\n"
                      "// ImGuiColorTextEdit in an isolated distimgui plugin.\n"
                      "int main()\n"
                      "{\n"
                      "    std::vector<int> values = {3, 1, 4, 1, 5, 9, 2, 6};\n"
                      "    int sum = 0;\n"
                      "    for (int value : values)\n"
                      "        sum += value;\n"
                      "    std::printf(\"sum = %d\\n\", sum);\n"
                      "    return 0;\n"
                      "}\n";

void Ui(void* /*user*/)
{
    ImGui::SetNextWindowSize(ImVec2(980.0f, 660.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("ImGuiColorTextEdit");

    if (ImGui::BeginCombo("language", g_languages.empty() ? "None" : g_languages[static_cast<std::size_t>(g_language_index)].c_str()))
    {
        for (std::size_t i = 0; i < g_languages.size(); ++i)
        {
            const bool selected = static_cast<int>(i) == g_language_index;
            if (ImGui::Selectable(g_languages[i].c_str(), selected))
            {
                g_language_index = static_cast<int>(i);
                ImGuiColorTextEdit::SetLanguage(g_editor, g_languages[i].c_str());
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Undo"))
    {
        ImGuiColorTextEdit::Undo(g_editor);
    }
    ImGui::SameLine();
    if (ImGui::Button("Redo"))
    {
        ImGuiColorTextEdit::Redo(g_editor);
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy"))
    {
        ImGuiColorTextEdit::Copy(g_editor);
    }
    ImGui::SameLine();
    if (ImGui::Button("Paste"))
    {
        ImGuiColorTextEdit::Paste(g_editor);
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("read-only", &g_read_only))
    {
        ImGuiColorTextEdit::SetReadOnlyEnabled(g_editor, g_read_only);
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("line numbers", &g_line_numbers))
    {
        ImGuiColorTextEdit::SetShowLineNumbersEnabled(g_editor, g_line_numbers);
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("word wrap", &g_word_wrap))
    {
        ImGuiColorTextEdit::SetWordWrapEnabled(g_editor, g_word_wrap);
    }
    ImGui::SameLine();
    if (ImGui::Button("palette"))
    {
        g_dark = !g_dark;
        if (g_dark)
        {
            ImGuiColorTextEdit::SetDarkPalette(g_editor);
        }
        else
        {
            ImGuiColorTextEdit::SetLightPalette(g_editor);
        }
    }

    const float footer = ImGui::GetFrameHeightWithSpacing() + 4.0f;
    ImGuiColorTextEdit::ShowEditor(g_editor, "source", ImVec2(0.0f, -footer));

    int line = 0;
    int index = 0;
    ImGuiColorTextEdit::GetCursorPosition(g_editor, &line, &index);
    const int changes = ImGuiColorTextEdit::GetChangeCount(g_editor);
    ImGui::Text("lines: %d | cursor: %d:%d | changes: %d", ImGuiColorTextEdit::GetLineCount(g_editor), line, index, changes);
    g_last_changes = changes;

    ImGui::End();
}
}  // namespace

int main(int argc, char** argv)
{
#if defined(CT_DEMO_DIRECT)
    (void)argc;
    (void)argv;
#else
    const char* plugin_path = argc > 1 ? argv[1] : "libdistimgui_colortextedit_iplugin.dll";
#endif

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    if (distimgui_fonts_apply() != 0)
    {
        std::fprintf(stderr, "font module failed\n");
        return 1;
    }
    ImGui::GetIO().Fonts->AddFontDefault();

#if defined(CT_DEMO_DIRECT)
    if (!ImGuiColorTextEdit::Available() || !ImGuiColorTextEdit::Initialize())
    {
        std::fprintf(stderr, "editor plugin is not available\n");
        return 2;
    }
#else
    distimgui_render_caps caps = {};
    caps.struct_size = sizeof(caps);
    std::snprintf(caps.backend, sizeof(caps.backend), "%s", "opengl3");
    caps.pixel_formats = DISTIMGUI_TEXTURE_RGBA32 | DISTIMGUI_TEXTURE_ALPHA8;
    caps.max_texture_size = 16384u;
    caps.flags = DISTIMGUI_RENDER_FLAG_TEXTURE_UPDATES;
    distimgui_host_services_set_render_caps(&caps);

    g_plugin = distimgui_loader_plugin_open(plugin_path);
    if (g_plugin == nullptr)
    {
        std::fprintf(stderr, "cannot open %s: %s\n", plugin_path, distimgui_loader_error());
        return 2;
    }
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(g_plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
    {
        std::fprintf(stderr, "plugin init failed: %s\n", reason != nullptr ? reason : "(no reason)");
        return 3;
    }
#endif

    g_languages = ImGuiColorTextEdit::GetLanguageNames();
    g_editor = ImGuiColorTextEdit::CreateEditor();
    ImGuiColorTextEdit::SetText(g_editor, kSample);
    ImGuiColorTextEdit::SetLanguage(g_editor, "C++");
    for (std::size_t i = 0; i < g_languages.size(); ++i)
    {
        if (g_languages[i] == "C++")
        {
            g_language_index = static_cast<int>(i);
        }
    }

    distimgui_display_desc description = {};
    description.width = 1024;
    description.height = 700;
    description.title = "ImGuiColorTextEdit - distimgui";
    description.visible = 1;
    distimgui_display* display = nullptr;
    if (distimgui_display_create(&description, &display) != 0)
    {
        std::fprintf(stderr, "display failed (backend '%s')\n", distimgui_backend_current());
        return 4;
    }
    const int status = distimgui_display_run(display, Ui, nullptr);
    distimgui_display_destroy(display);

    ImGuiColorTextEdit::DestroyEditor(g_editor);
#if defined(CT_DEMO_DIRECT)
    ImGuiColorTextEdit::Shutdown();
#else
    distimgui_loader_plugin_shutdown(g_plugin);
    distimgui_loader_plugin_close(g_plugin);
    distimgui_host_services_reset();
#endif
    ImGui::DestroyContext();
    return status;
}
