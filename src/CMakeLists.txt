# The unmodified upstream editor, compiled against the host's Dear ImGui headers for types only.
add_library(distimgui_ct_texteditor STATIC
    "${DISTIMGUICT_THIRD_PARTY_DIR}/TextEditor.cpp")
target_include_directories(distimgui_ct_texteditor PUBLIC
    "${DISTIMGUICT_THIRD_PARTY_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}")
set_target_properties(distimgui_ct_texteditor PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)

# The plugin: tunnel adapters plus the Dear ImGui API adapter that calls the host through the UI
# tunnel (host services version 5). No Dear ImGui source is linked or compiled here.
add_library(distimgui_colortextedit_plugin SHARED
    plugin.cpp
    imgui_tunnel_shim.cpp)
target_include_directories(distimgui_colortextedit_plugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${DISTIMGUI_INCLUDE_DIR}"
    "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
    "${DISTIMGUICT_THIRD_PARTY_DIR}")
target_compile_definitions(distimgui_colortextedit_plugin PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
target_compile_options(distimgui_colortextedit_plugin PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(distimgui_colortextedit_plugin PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(distimgui_colortextedit_plugin PRIVATE distimgui_ct_texteditor)
if(WIN32)
    target_link_options(distimgui_colortextedit_plugin PRIVATE
        -static-libgcc -static-libstdc++
        -Wl,--no-undefined
        -Wl,--exclude-libs,ALL
        -Wl,--enable-runtime-pseudo-reloc)
else()
    target_link_options(distimgui_colortextedit_plugin PRIVATE
        -static-libgcc -static-libstdc++
        -Wl,-z,defs
        -Wl,--exclude-libs,ALL)
endif()
