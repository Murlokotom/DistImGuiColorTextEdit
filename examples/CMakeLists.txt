# The interactive demo: a display module plus the editor plugin; no graphics header in the app.
set(DISTIMGUICT_DISPLAY "glfw_gl3" CACHE STRING "Display module used by the editor demo")
set(_display "DistImgui::imgui_display_${DISTIMGUICT_DISPLAY}")
if(NOT TARGET ${_display})
    message(FATAL_ERROR "the installed package has no ${_display}; set DISTIMGUICT_DISPLAY to a display module this composition provides")
endif()

add_executable(editor_demo editor_demo/main.cpp)
target_include_directories(editor_demo PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_options(editor_demo PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(editor_demo PRIVATE
    ${_display}
    DistImgui::imgui_fonts_stb
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services)
add_dependencies(editor_demo distimgui_colortextedit_plugin)
