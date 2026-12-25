cmake_minimum_required(VERSION 3.20)
project(DistImGuiColorTextEdit VERSION 0.1.0 LANGUAGES CXX)

# ImGuiColorTextEdit as an isolated distimgui widget plugin. The plugin embeds the unmodified
# upstream editor (third_party/ImGuiColorTextEdit) and a private, hidden copy of Dear ImGui, and
# exposes free functions (ImGuiColorTextEdit::ShowEditor, ...) over the distimgui C ABI.
#
# Build against an installed distimgui (0.3 dev or newer, host services v4):
#   cmake -S . -B build -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui
#   cmake --build build
#   ctest --test-dir build

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/VendorImgui.cmake)
distimgui_ct_find_imgui(DISTIMGUICT_IMGUI_DIR)
message(STATUS "ImGuiColorTextEdit: private Dear ImGui at ${DISTIMGUICT_IMGUI_DIR}")

find_package(DistImgui CONFIG REQUIRED)
if(NOT DISTIMGUI_INCLUDE_DIR)
    get_filename_component(DistImgui_PREFIX "${DistImgui_DIR}/../../.." ABSOLUTE)
    set(DISTIMGUI_INCLUDE_DIR "${DistImgui_PREFIX}/include")
endif()
if(NOT EXISTS "${DISTIMGUI_INCLUDE_DIR}/host/distimgui_host.h")
    message(FATAL_ERROR "distimgui headers not found at ${DISTIMGUI_INCLUDE_DIR}")
endif()
message(STATUS "ImGuiColorTextEdit: distimgui headers at ${DISTIMGUI_INCLUDE_DIR}")

set(DISTIMGUICT_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ImGuiColorTextEdit")

option(DISTIMGUICT_BUILD_TESTS "Build the editor smoke test" ON)
option(DISTIMGUICT_BUILD_EXAMPLES "Build the interactive editor demo" ON)

add_subdirectory(src)
if(DISTIMGUICT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(DISTIMGUICT_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
