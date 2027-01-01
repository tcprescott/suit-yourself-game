cmake_minimum_required(VERSION 3.16)
project(modcheck LANGUAGES C CXX)

set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_subdirectory("${ROOT}/libs/scripting" scripting EXCLUDE_FROM_ALL)

# The check itself is the game's, which the mod editor uses.
add_library(mod_check STATIC "${ROOT}/recomp/runtime/src/fs_mod_check.cpp")
target_compile_features(mod_check PUBLIC cxx_std_20)
target_include_directories(mod_check PUBLIC "${ROOT}/recomp/runtime/include")
target_link_libraries(mod_check PUBLIC scripting)

add_executable(modcheck modcheck.cpp)
target_link_libraries(modcheck PRIVATE mod_check)
add_executable(modcheck_tests tests.cpp)
target_link_libraries(modcheck_tests PRIVATE mod_check)
add_executable(mod_copies copies.cpp)
target_link_libraries(mod_copies PRIVATE mod_check)

# Every built-in mod and example, and every script in the documentation.
enable_testing()
add_test(NAME examples COMMAND modcheck --strict "${ROOT}/libs/scripting/examples")
add_test(NAME builtin COMMAND modcheck --strict "${ROOT}/libs/scripting/builtin")
add_test(NAME guide COMMAND modcheck --strict "${ROOT}/recomp/docs/modding" "${ROOT}/recomp/docs/mods.md")
add_test(NAME events_in_docs COMMAND modcheck --documented "${ROOT}/recomp/docs/mods.md" "${ROOT}/recomp/docs/modding/ai-instructions.md")
add_test(NAME mistakes COMMAND modcheck_tests)
add_test(NAME two_copies COMMAND mod_copies "${ROOT}/libs/scripting/examples" "${ROOT}/libs/scripting/builtin")
