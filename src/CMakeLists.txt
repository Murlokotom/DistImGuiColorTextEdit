# Private Dear ImGui and the unmodified upstream editor sources, linked only into the plugin.

add_library(distimgui_ct_imgui_private STATIC
    "${DISTIMGUICT_IMGUI_DIR}/imgui.cpp"
    "${DISTIMGUICT_IMGUI_DIR}/imgui_draw.cpp"
    "${DISTIMGUICT_IMGUI_DIR}/imgui_tables.cpp"
    "${DISTIMGUICT_IMGUI_DIR}/imgui_widgets.cpp")
target_include_directories(distimgui_ct_imgui_private PUBLIC "${DISTIMGUICT_IMGUI_DIR}")
set_target_properties(distimgui_ct_imgui_private PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)

add_library(distimgui_ct_texteditor STATIC
    "${DISTIMGUICT_THIRD_PARTY_DIR}/TextEditor.cpp")
target_include_directories(distimgui_ct_texteditor PUBLIC
    "${DISTIMGUICT_THIRD_PARTY_DIR}"
    "${DISTIMGUICT_IMGUI_DIR}")
set_target_properties(distimgui_ct_texteditor PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(distimgui_ct_texteditor PUBLIC distimgui_ct_imgui_private)

add_library(distimgui_colortextedit_plugin SHARED plugin.cpp)
target_include_directories(distimgui_colortextedit_plugin PRIVATE
    "${DISTIMGUI_INCLUDE_DIR}"
    "${DISTIMGUICT_IMGUI_DIR}"
    "${DISTIMGUICT_THIRD_PARTY_DIR}")
target_compile_options(distimgui_colortextedit_plugin PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(distimgui_colortextedit_plugin PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(distimgui_colortextedit_plugin PRIVATE distimgui_ct_texteditor distimgui_ct_imgui_private)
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
