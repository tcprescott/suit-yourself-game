cmake_minimum_required(VERSION 3.16)
project(boardeditor VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(BOARDEDITOR_TOP_LEVEL ON)
else()
  set(BOARDEDITOR_TOP_LEVEL OFF)
endif()
option(BOARDEDITOR_TESTS "Build the tests and the picture tool" ${BOARDEDITOR_TOP_LEVEL})

if(NOT TARGET boardsettings)
  set(BOARDFILE_TESTS OFF CACHE BOOL "" FORCE)
  set(BOARDFILE_TOOL OFF CACHE BOOL "" FORCE)
  add_subdirectory(../boardfile boardfile)
endif()

# The program that uses the editor brings its own Dear ImGui, as a target named imgui.
if(NOT TARGET imgui)
  include(FetchContent)
  FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b-docking.tar.gz)
  FetchContent_MakeAvailable(imgui)
  add_library(imgui STATIC ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
              ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
              ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
  target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR})
  target_compile_features(imgui PUBLIC cxx_std_17)
endif()

add_library(boardeditor STATIC src/art.cpp src/document.cpp src/editor.cpp src/preview.cpp)
target_include_directories(boardeditor PUBLIC include)
target_link_libraries(boardeditor PUBLIC boardsettings PRIVATE imgui)
target_compile_features(boardeditor PUBLIC cxx_std_17)
if(MSVC)
  target_compile_options(boardeditor PRIVATE /W4)
else()
  target_compile_options(boardeditor PRIVATE -Wall -Wextra)
endif()

if(BOARDEDITOR_TESTS)
  enable_testing()
  add_executable(document_tests tests/document_tests.cpp)
  target_link_libraries(document_tests PRIVATE boardeditor)
  add_test(NAME document_tests COMMAND document_tests)
  add_executable(editorshot tools/editorshot.cpp)
  target_link_libraries(editorshot PRIVATE boardeditor imgui)
  add_test(NAME editor_screen COMMAND editorshot --test)
endif()
