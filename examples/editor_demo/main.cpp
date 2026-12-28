// Interactive editor demo: distimgui::Runner owns the window, context, platform/renderer and plugin
// loading; the editor plugin draws inside the Runner frame. The same source is built in each mode.

#include "distimgui_colortextedit/colortextedit.hpp"

#include "imgui.h"

#include "sdk/distimgui_runner.hpp"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#if !defined(DISTIMGUICOLORTEXTEDIT_STATIC) && !defined(DISTIMGUICOLORTEXTEDIT_SHARED)
#define CT_DEMO_IPLUGIN 1
#endif

namespace
{
int g_editor = 0;
std::vector<std::string> g_languages;
int g_language_index = 0;
bool g_read_only = false;
bool g_line_numbers = true;
bool g_word_wrap = false;
bool g_dark = true;
int g_last_changes = 0;

const char* const kPluginFileName =
#if defined(_WIN32)
    "libdistimgui_colortextedit_iplugin.dll";
#else
    "libdistimgui_colortextedit_iplugin.so";
#endif

const char* kSample = "#include <cstdio>\n"
                      "#include <vector>\n"
                      "\n"
                      "// ImGuiColorTextEdit in a distimgui widget plugin.\n"
                      "int main()\n"
                      "{\n"
                      "    std::vector<int> values = {3, 1, 4, 1, 5, 9, 2, 6};\n"
                      "    int sum = 0;\n"
                      "    for (int value : values)\n"
                      "        sum += value;\n"
                      "    std::printf(\"sum = %d\\n\", sum);\n"
                      "    return 0;\n"
                      "}\n";

std::string ExecutableDir(const char* argv0)
{
#if defined(_WIN32)
    char buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (length > 0 && length < sizeof(buffer))
    {
        return std::filesystem::path(std::string(buffer, length)).parent_path().string();
    }
#elif defined(__linux__)
    char buffer[4096] = {};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0)
    {
        buffer[length] = '\0';
        return std::filesystem::path(std::string(buffer, static_cast<std::size_t>(length))).parent_path().string();
    }
#endif
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::weakly_canonical(std::filesystem::absolute(argv0), ec);
    return ec ? std::filesystem::current_path().string() : path.parent_path().string();
}

std::string PluginPath(const char* argv0)
{
    const std::filesystem::path beside_exe = std::filesystem::path(ExecutableDir(argv0)) / kPluginFileName;
    std::error_code ec;
    if (std::filesystem::exists(beside_exe, ec))
    {
        return beside_exe.string();
    }
    return kPluginFileName;
}

void DrawUi()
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
#if defined(CT_DEMO_IPLUGIN)
    const std::string plugin_path = argc > 1 ? argv[1] : PluginPath(argc > 0 ? argv[0] : nullptr);
#else
    (void)argc;
    (void)argv;
#endif

    distimgui::RunnerParams params;
    params.window.title = "ImGuiColorTextEdit - distimgui";
    params.window.width = 1024;
    params.window.height = 700;
    params.window.visible = true;
    params.show_gui = []()
    {
        DrawUi();
    };

    distimgui::Runner runner(params);
    if (!runner.Initialize())
    {
        std::fprintf(stderr, "demo: %s\n", runner.Error().c_str());
        return 1;
    }

#if defined(CT_DEMO_IPLUGIN)
    std::string error;
    if (!runner.LoadPlugin(plugin_path, &error))
    {
        std::fprintf(stderr, "demo: cannot load %s: %s\n", plugin_path.c_str(), error.c_str());
        runner.Shutdown();
        return 2;
    }
#endif

    if (!ImGuiColorTextEdit::Available() || !ImGuiColorTextEdit::Initialize())
    {
        std::fprintf(stderr, "demo: editor plugin is not available\n");
        runner.Shutdown();
        return 2;
    }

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

    while (runner.BeginFrame())
    {
        runner.Params().show_gui();
        runner.EndFrame();
    }

    ImGuiColorTextEdit::DestroyEditor(g_editor);
    g_editor = 0;
    ImGuiColorTextEdit::Shutdown();
    runner.Shutdown();
    return 0;
}
