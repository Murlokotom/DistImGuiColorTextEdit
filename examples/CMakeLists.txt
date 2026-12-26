# Interactive demo in every enabled plugin mode: one executable per mode, one common source.
function(distimgui_ct_demo_host target plugin_target is_iplugin)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    distimgui_copy_prefix_dlls(${target})
    target_link_libraries(${target} PRIVATE
        ${plugin_target}
        DistImgui::runtime
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_fonts_freetype)
    # In SEPARATED_SHARED the backend display module (or backend plugin) is a separate target;
    # in single modes it is inside the runtime, so no extra target exists.
    foreach(_backend IN LISTS DistImgui_BACKENDS)
        string(TOLOWER "${_backend}" _lower)
        if(TARGET DistImgui::imgui_display_${_lower})
            target_link_libraries(${target} PRIVATE DistImgui::imgui_display_${_lower})
        elseif(TARGET DistImgui::backend_${_lower})
            target_link_libraries(${target} PRIVATE DistImgui::backend_${_lower})
        endif()
    endforeach()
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

if(STATIC)
    add_executable(editor_demo_static editor_demo/main.cpp)
    distimgui_ct_demo_host(editor_demo_static distimgui_colortextedit_static FALSE)
endif()
if(SHARED)
    add_executable(editor_demo_shared editor_demo/main.cpp)
    distimgui_ct_demo_host(editor_demo_shared distimgui_colortextedit_shared FALSE)
    distimgui_copy_target_dll(editor_demo_shared distimgui_colortextedit_shared)
endif()
if(IPLUGIN)
    add_executable(editor_demo_iplugin editor_demo/main.cpp)
    distimgui_ct_demo_host(editor_demo_iplugin distimgui_colortextedit_iplugin TRUE)
endif()
