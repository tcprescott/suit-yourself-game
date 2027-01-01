cmake_minimum_required(VERSION 3.16)
project(miimaker VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  # By itself, only the part that draws nothing is built, with its test.
  enable_testing()
  add_subdirectory(../mii mii)
  add_executable(miimaker_tests tests/tests.cpp src/faces.cpp)
  target_include_directories(miimaker_tests PRIVATE include)
  target_link_libraries(miimaker_tests PRIVATE mii)
  add_test(NAME miimaker_tests COMMAND miimaker_tests)
  return()
endif()

# The program that includes this brings the targets mii, boardeditor (for its look) and imgui.
add_library(miimaker STATIC src/faces.cpp src/maker.cpp)
target_include_directories(miimaker PUBLIC include PRIVATE ../boardeditor/src)
target_link_libraries(miimaker PUBLIC mii PRIVATE boardeditor imgui)
target_compile_features(miimaker PUBLIC cxx_std_20)
if(MSVC)
  target_compile_options(miimaker PRIVATE /W4)
else()
  target_compile_options(miimaker PRIVATE -Wall -Wextra)
endif()
