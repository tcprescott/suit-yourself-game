cmake_minimum_required(VERSION 3.16)
project(modeditor VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(MODEDITOR_TOP_LEVEL ON)
else()
  set(MODEDITOR_TOP_LEVEL OFF)
endif()
option(MODEDITOR_TESTS "Build the tests" ${MODEDITOR_TOP_LEVEL})

# Into the build folder, without making everything compile again each time CMake runs.
function(write_if_changed name text)
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/${name}.new "${text}")
  configure_file(${CMAKE_CURRENT_BINARY_DIR}/${name}.new ${CMAKE_CURRENT_BINARY_DIR}/${name} COPYONLY)
endfunction()

include(FetchContent)
# The program that uses the editor brings its own Dear ImGui, as a target named imgui.
if(NOT TARGET imgui)
  FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b-docking.tar.gz)
  FetchContent_MakeAvailable(imgui)
  add_library(imgui STATIC ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
              ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
              ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
  target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR})
  target_compile_features(imgui PUBLIC cxx_std_17)
endif()

# The text box with colours (MIT license). It has no CMakeLists.txt of its own.
FetchContent_Declare(texteditor
  GIT_REPOSITORY https://github.com/goossens/ImGuiColorTextEdit.git
  GIT_TAG ba9882a455ecb21e5f1ae4a009afab388ce14a17)
FetchContent_MakeAvailable(texteditor)
# It is written for Dear ImGui 1.92 and later. These four lines are all that 1.91 doesn't know.
file(READ ${texteditor_SOURCE_DIR}/TextEditor.cpp source)
string(REPLACE "ImGui::GetStyle().FontScaleDpi" "ImGui::GetIO().FontGlobalScale" source "${source}")
string(REPLACE "style.FontScaleDpi" "ImGui::GetIO().FontGlobalScale" source "${source}")
string(REPLACE "context->PlatformImeData.WantTextInput = true;" "" source "${source}")
string(REPLACE "context->PlatformImeData.ViewportId = ImGui::GetCurrentWindow()->Viewport->ID;" "" source "${source}")
write_if_changed(TextEditor.cpp "${source}")

# The examples of libs/scripting, to start a mod from.
set(examples "")
file(GLOB files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../scripting/examples/*.luau)
foreach(file ${files})
  get_filename_component(name ${file} NAME_WE)
  file(READ ${file} text)
  string(APPEND examples "{\"${name}\", R\"luau(${text})luau\"},\n")
endforeach()
write_if_changed(examples.inc "${examples}")

add_library(modeditor STATIC src/editor.cpp ${CMAKE_CURRENT_BINARY_DIR}/TextEditor.cpp)
target_include_directories(modeditor PUBLIC include PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_include_directories(modeditor SYSTEM PRIVATE ${texteditor_SOURCE_DIR})
target_link_libraries(modeditor PRIVATE imgui)
target_compile_features(modeditor PUBLIC cxx_std_17)
if(MSVC)
  set_source_files_properties(src/editor.cpp PROPERTIES COMPILE_OPTIONS /W4)
else()
  set_source_files_properties(src/editor.cpp PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
endif()

if(MODEDITOR_TESTS)
  enable_testing()
  # The game's own check, which needs the script library.
  if(NOT TARGET mod_check)
    set(SCRIPTING_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory(../../tools/modcheck modcheck EXCLUDE_FROM_ALL)
  endif()
  add_executable(modeditor_tests tests/tests.cpp)
  target_link_libraries(modeditor_tests PRIVATE modeditor mod_check imgui)
  add_test(NAME modeditor_tests COMMAND modeditor_tests)
endif()
