# The smoke test drives the plugin through the ImGui-like free functions in colortextedit.hpp.
add_executable(editor_smoke_test editor_smoke/main.cpp)
target_compile_options(editor_smoke_test PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(editor_smoke_test PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(editor_smoke_test PRIVATE
    DistImgui::imgui_core
    DistImgui::imgui_widgets
    DistImgui::imgui_fonts_stb
    DistImgui::imgui_renderer_null
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_abi)
add_dependencies(editor_smoke_test distimgui_colortextedit_plugin)
add_test(NAME editor_smoke COMMAND editor_smoke_test $<TARGET_FILE:distimgui_colortextedit_plugin>)

# Isolation: the plugin depends on no host library and no Dear ImGui DLL.
find_program(DISTIMGUICT_PYTHON NAMES python python3)
find_program(DISTIMGUICT_OBJDUMP NAMES objdump HINTS "C:/msys64/ucrt64/bin")
if(DISTIMGUICT_PYTHON AND DISTIMGUICT_OBJDUMP)
    add_test(NAME editor_no_host_imports
        COMMAND "${DISTIMGUICT_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/check_isolated.py"
                --binary $<TARGET_FILE:distimgui_colortextedit_plugin>
                --objdump "${DISTIMGUICT_OBJDUMP}"
                --forbid imgui dist_imgui)
endif()
