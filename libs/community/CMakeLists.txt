cmake_minimum_required(VERSION 3.16)
project(community VERSION 0.1.0 LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(COMMUNITY_TOP_LEVEL ON)
else()
  set(COMMUNITY_TOP_LEVEL OFF)
endif()
option(COMMUNITY_TESTS "Build the tests and the picture tool" ${COMMUNITY_TOP_LEVEL})

if(NOT TARGET boardeditor)
  set(BOARDEDITOR_TESTS OFF CACHE BOOL "" FORCE)
  add_subdirectory(../boardeditor boardeditor)
endif()

include(FetchContent)
FetchContent_Declare(miniz
  GIT_REPOSITORY https://github.com/richgel999/miniz.git
  GIT_TAG 77d0dce8627735138c51770d1799a1ef48f2117d) # 3.1.2
FetchContent_GetProperties(miniz)
if(NOT miniz_POPULATED)
  FetchContent_Populate(miniz)
endif()
# Only the parts that read a .zip, built here so that none of miniz's zlib names meet the real zlib.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/miniz/miniz_export.h "#define MINIZ_EXPORT\n")
add_library(community_miniz STATIC ${miniz_SOURCE_DIR}/miniz.c ${miniz_SOURCE_DIR}/miniz_tdef.c
            ${miniz_SOURCE_DIR}/miniz_tinfl.c ${miniz_SOURCE_DIR}/miniz_zip.c)
target_include_directories(community_miniz SYSTEM PUBLIC ${miniz_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/miniz)
target_compile_definitions(community_miniz PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

find_package(Threads REQUIRED)
add_library(community STATIC src/boards.cpp src/catalog.cpp src/files.cpp src/gzip.cpp src/json.cpp src/pack.cpp src/packs.cpp
            src/release.cpp src/window.cpp src/worker.cpp src/zip.cpp)
target_include_directories(community PUBLIC include)
target_link_libraries(community PUBLIC boardsettings Threads::Threads PRIVATE boardeditor imgui community_miniz)
target_compile_features(community PUBLIC cxx_std_20)
if(MSVC)
  target_compile_options(community PRIVATE /W4 /utf-8)
else()
  target_compile_options(community PRIVATE -Wall -Wextra)
  # These files read what strangers send. Should a mistake slip through, the game stops instead of overwriting memory.
  target_compile_definitions(community PRIVATE _GLIBCXX_ASSERTIONS _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(community PRIVATE -fsanitize=array-bounds -fsanitize-trap=array-bounds)
  endif()
endif()

if(COMMUNITY_TESTS)
  enable_testing()
  add_executable(community_tests tests/tests.cpp)
  target_include_directories(community_tests PRIVATE src)
  target_link_libraries(community_tests PRIVATE community community_miniz)
  add_test(NAME community_tests COMMAND community_tests)
endif()
