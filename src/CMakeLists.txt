# Shared compile settings for the three plugin modes.
set(DISTIMGUICT_PLUGIN_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/plugin.cpp"
    "${DISTIMGUICT_THIRD_PARTY_DIR}/TextEditor.cpp")
set(DISTIMGUICT_DIRECT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/direct.cpp")

function(distimgui_ct_configure_target target)
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/third_party>"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/third_party/ImGuiColorTextEdit>"
        "$<INSTALL_INTERFACE:include>"
        "$<INSTALL_INTERFACE:include/ImGuiColorTextEdit>")
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${DISTIMGUI_INCLUDE_DIR}"
        "${DISTIMGUICT_IMGUI_INCLUDE_DIR}"
        "${DISTIMGUICT_THIRD_PARTY_DIR}")
    target_compile_definitions(${target} PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(${target} PUBLIC DistImgui::imgui_config)
    set_target_properties(${target} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON)
endfunction()

# STATIC: a single archive linked into the executable; uses the host's Dear ImGui directly.
if(STATIC)
    add_library(distimgui_colortextedit_static STATIC ${DISTIMGUICT_PLUGIN_SOURCES} ${DISTIMGUICT_DIRECT_SOURCES})
    distimgui_ct_configure_target(distimgui_colortextedit_static)
    target_compile_definitions(distimgui_colortextedit_static PRIVATE DISTIMGUICOLORTEXTEDIT_STATIC=1 DISTIMGUICOLORTEXTEDIT_DIRECT=1)
    target_compile_definitions(distimgui_colortextedit_static INTERFACE DISTIMGUICOLORTEXTEDIT_STATIC=1)
    target_link_libraries(distimgui_colortextedit_static PUBLIC DistImgui::runtime)
    if(TARGET DistImgui::dist_imgui_host_services)
        target_link_libraries(distimgui_colortextedit_static PUBLIC DistImgui::dist_imgui_host_services)
    endif()
    set_target_properties(distimgui_colortextedit_static PROPERTIES
        CXX_STANDARD ${DISTIMGUICT_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_colortextedit_static
        EXPORT_NAME plugin_static)
endif()

# SHARED: an unisolated DLL + import library linked to the host shared runtime (same compiler/CRT).
if(SHARED)
    add_library(distimgui_colortextedit_shared SHARED ${DISTIMGUICT_PLUGIN_SOURCES} ${DISTIMGUICT_DIRECT_SOURCES})
    distimgui_ct_configure_target(distimgui_colortextedit_shared)
    target_compile_definitions(distimgui_colortextedit_shared PRIVATE DISTIMGUICOLORTEXTEDIT_SHARED=1 DISTIMGUICOLORTEXTEDIT_DIRECT=1)
    target_compile_definitions(distimgui_colortextedit_shared INTERFACE DISTIMGUICOLORTEXTEDIT_SHARED=1)
    target_link_libraries(distimgui_colortextedit_shared PUBLIC DistImgui::runtime)
    if(TARGET DistImgui::dist_imgui_host_services)
        target_link_libraries(distimgui_colortextedit_shared PUBLIC DistImgui::dist_imgui_host_services)
    endif()
    set_target_properties(distimgui_colortextedit_shared PROPERTIES
        CXX_VISIBILITY_PRESET default
        VISIBILITY_INLINES_HIDDEN OFF)
    if(WIN32)
        target_link_options(distimgui_colortextedit_shared PRIVATE
            -Wl,--export-all-symbols -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_colortextedit_shared PRIVATE -Wl,-z,defs)
    endif()
    set_target_properties(distimgui_colortextedit_shared PROPERTIES
        CXX_STANDARD ${DISTIMGUICT_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_colortextedit_shared
        EXPORT_NAME plugin_shared)
endif()

# IPLUGIN: an isolated DLL with its own CRT, no Dear ImGui source and no host link dependency.
if(IPLUGIN)
    add_library(distimgui_colortextedit_iplugin SHARED
        ${DISTIMGUICT_PLUGIN_SOURCES}
        "${CMAKE_CURRENT_SOURCE_DIR}/imgui_tunnel_shim.cpp")
    distimgui_ct_configure_target(distimgui_colortextedit_iplugin)
    target_compile_definitions(distimgui_colortextedit_iplugin PRIVATE DISTIMGUICOLORTEXTEDIT_IPLUGIN=1)
    target_compile_definitions(distimgui_colortextedit_iplugin INTERFACE DISTIMGUICOLORTEXTEDIT_IPLUGIN=1)
    if(WIN32)
        # Isolated plugin: statically link the C/C++ runtime and winpthread into the DLL.
        target_link_options(distimgui_colortextedit_iplugin PRIVATE
            -static -Wl,--no-undefined -Wl,--exclude-libs,ALL -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_colortextedit_iplugin PRIVATE
            -static-libgcc -static-libstdc++ -Wl,-z,defs -Wl,--exclude-libs,ALL)
    endif()
    set_target_properties(distimgui_colortextedit_iplugin PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_colortextedit_iplugin
        EXPORT_NAME plugin_iplugin)
endif()

set(DISTIMGUICT_HAVE_STATIC ${STATIC})
set(DISTIMGUICT_HAVE_SHARED ${SHARED})
set(DISTIMGUICT_HAVE_IPLUGIN ${IPLUGIN})
