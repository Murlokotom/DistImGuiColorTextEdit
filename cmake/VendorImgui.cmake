# Pinned Dear ImGui sources for the private copy compiled into the plugin (same pin as distimgui
# 0.2/0.3: docking v1.93.1). The plugin never links the host's Dear ImGui; this copy is hidden
# inside the plugin shared library.
set(DISTIMGUICT_IMGUI_COMMIT "144727fad6ded3055d388dadc4072c9c25ee1891")
set(DISTIMGUICT_IMGUI_URL
    "https://github.com/ocornut/imgui/archive/144727fad6ded3055d388dadc4072c9c25ee1891.zip")
set(DISTIMGUICT_IMGUI_SHA256
    "a246cf3d961e295d2a1ab0c46fbe98fddbc10c594a6b49890d5b37789f630fe8")

function(distimgui_ct_find_imgui out_dir)
    if(DISTIMGUICT_IMGUI_SOURCE_DIR AND EXISTS "${DISTIMGUICT_IMGUI_SOURCE_DIR}/imgui.cpp")
        set(${out_dir} "${DISTIMGUICT_IMGUI_SOURCE_DIR}" PARENT_SCOPE)
        return()
    endif()
    if(DEFINED ENV{DISTIMGUI_VENDOR_CACHE})
        set(shared_cache "$ENV{DISTIMGUI_VENDOR_CACHE}/imgui/src/imgui-${DISTIMGUICT_IMGUI_COMMIT}")
        if(EXISTS "${shared_cache}/imgui.cpp")
            message(STATUS "ImGuiColorTextEdit: using shared vendor cache ${shared_cache}")
            set(${out_dir} "${shared_cache}" PARENT_SCOPE)
            return()
        endif()
    endif()
    set(cache_dir "${CMAKE_BINARY_DIR}/_vendor/imgui")
    set(extracted "${cache_dir}/imgui-${DISTIMGUICT_IMGUI_COMMIT}")
    if(NOT EXISTS "${extracted}/imgui.cpp")
        file(MAKE_DIRECTORY "${cache_dir}")
        set(archive "${cache_dir}/imgui.zip")
        if(NOT EXISTS "${archive}")
            message(STATUS "ImGuiColorTextEdit: downloading pinned Dear ImGui ${DISTIMGUICT_IMGUI_COMMIT}")
            file(DOWNLOAD "${DISTIMGUICT_IMGUI_URL}" "${archive}" SHOW_PROGRESS TLS_VERIFY ON
                EXPECTED_HASH SHA256=${DISTIMGUICT_IMGUI_SHA256})
        endif()
        file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${cache_dir}")
    endif()
    if(NOT EXISTS "${extracted}/imgui.cpp")
        message(FATAL_ERROR "Dear ImGui sources not found at ${extracted}; set DISTIMGUICT_IMGUI_SOURCE_DIR")
    endif()
    set(${out_dir} "${extracted}" PARENT_SCOPE)
endfunction()
