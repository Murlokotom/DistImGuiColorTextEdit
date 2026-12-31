# Tests in every enabled plugin mode. STATIC and SHARED link the plugin directly; IPLUGIN loads
# the isolated DLL through distimgui's loader and UI tunnel. All modes must produce the same
# geometry hash (parity test).

find_package(Python3 COMPONENTS Interpreter)

function(distimgui_ct_test_target target plugin_target is_iplugin)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    distimgui_copy_prefix_dlls(${target})
    target_link_libraries(${target} PRIVATE
        ${plugin_target}
        DistImgui::runtime
        DistImgui::imgui_renderer_null
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_fonts_freetype)
    if(is_iplugin)
        target_link_libraries(${target} PRIVATE
            DistImgui::dist_imgui_loader
            DistImgui::dist_imgui_host_services
            DistImgui::dist_imgui_widget_tunnel
            DistImgui::dist_imgui_abi)
        add_dependencies(${target} ${plugin_target})
        distimgui_copy_target_dll(${target} ${plugin_target})
    endif()
endfunction()

set(DISTIMGUICT_PARITY_ARGS "")

if(STATIC)
    add_executable(editor_smoke_static editor_smoke/main.cpp)
    distimgui_ct_test_target(editor_smoke_static distimgui_colortextedit_static FALSE)
    add_test(NAME editor_smoke_static COMMAND editor_smoke_static)
    list(APPEND DISTIMGUICT_PARITY_ARGS --static-exe $<TARGET_FILE:editor_smoke_static>)
    add_executable(editor_upstream_static upstream_smoke/main.cpp)
    distimgui_ct_test_target(editor_upstream_static distimgui_colortextedit_static FALSE)
    add_test(NAME editor_upstream_static COMMAND editor_upstream_static)
endif()

if(SHARED)
    add_executable(editor_smoke_shared editor_smoke/main.cpp)
    distimgui_ct_test_target(editor_smoke_shared distimgui_colortextedit_shared FALSE)
    distimgui_copy_target_dll(editor_smoke_shared distimgui_colortextedit_shared)
    add_test(NAME editor_smoke_shared COMMAND editor_smoke_shared)
    list(APPEND DISTIMGUICT_PARITY_ARGS --shared-exe $<TARGET_FILE:editor_smoke_shared>)
    add_executable(editor_upstream_shared upstream_smoke/main.cpp)
    distimgui_ct_test_target(editor_upstream_shared distimgui_colortextedit_shared FALSE)
    distimgui_copy_target_dll(editor_upstream_shared distimgui_colortextedit_shared)
    add_test(NAME editor_upstream_shared COMMAND editor_upstream_shared)
endif()

if(IPLUGIN)
    add_executable(editor_smoke_iplugin editor_smoke/main.cpp)
    distimgui_ct_test_target(editor_smoke_iplugin distimgui_colortextedit_iplugin TRUE)
    add_test(NAME editor_smoke_iplugin
        COMMAND editor_smoke_iplugin $<TARGET_FILE:distimgui_colortextedit_iplugin>)
    list(APPEND DISTIMGUICT_PARITY_ARGS
        --iplugin-exe $<TARGET_FILE:editor_smoke_iplugin>
        --iplugin-plugin $<TARGET_FILE:distimgui_colortextedit_iplugin>)

    find_program(DISTIMGUICT_OBJDUMP NAMES objdump)
    if(Python3_Interpreter_FOUND AND DISTIMGUICT_OBJDUMP)
        add_test(NAME editor_no_host_imports
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_isolated.py"
                    --binary $<TARGET_FILE:distimgui_colortextedit_iplugin>
                    --objdump "${DISTIMGUICT_OBJDUMP}"
                    --forbid imgui dist_imgui)
    endif()
endif()

set(_mode_count 0)
if(STATIC)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(SHARED)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(IPLUGIN)
    math(EXPR _mode_count "${_mode_count} + 1")
endif()
if(Python3_Interpreter_FOUND AND _mode_count GREATER 1)
    add_test(NAME editor_mode_parity
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_parity.py"
                ${DISTIMGUICT_PARITY_ARGS})
endif()
