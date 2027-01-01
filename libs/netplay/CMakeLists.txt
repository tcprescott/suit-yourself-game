cmake_minimum_required(VERSION 3.16)
project(netplay VERSION 0.2.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(NETPLAY_TOP_LEVEL ON)
else()
  set(NETPLAY_TOP_LEVEL OFF)
endif()
option(NETPLAY_TESTS "Build the tests" ${NETPLAY_TOP_LEVEL})
option(NETPLAY_SERVER "Build the roomserver command" ${NETPLAY_TOP_LEVEL})

# The name of an mbedTLS 3 target, or nothing for a client without wss addresses.
set(NETPLAY_MBEDTLS "" CACHE STRING "mbedTLS targets for encrypted connections")

find_package(Threads REQUIRED)

add_library(netplay STATIC src/protocol.cpp src/socket.cpp src/server.cpp src/client.cpp
  src/websocket.cpp src/tls.cpp src/fair.cpp src/delivery.cpp src/words.cpp)
target_include_directories(netplay PUBLIC include)
target_compile_features(netplay PUBLIC cxx_std_17)
target_link_libraries(netplay PUBLIC Threads::Threads)
if(NETPLAY_MBEDTLS)
  target_link_libraries(netplay PRIVATE ${NETPLAY_MBEDTLS})
  target_compile_definitions(netplay PRIVATE NETPLAY_TLS)
endif()
if(WIN32)
  target_link_libraries(netplay PUBLIC ws2_32)
endif()
if(MSVC)
  target_compile_options(netplay PRIVATE /W4)
else()
  target_compile_options(netplay PRIVATE -Wall -Wextra -Wpedantic)
  # These files read what strangers send. Should a mistake slip through, the game stops instead of overwriting memory.
  target_compile_definitions(netplay PRIVATE _GLIBCXX_ASSERTIONS _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(netplay PRIVATE -fsanitize=array-bounds -fsanitize-trap=array-bounds)
  endif()
endif()

# The page for phones, as a part of the program. Our privacy policy is left out: it is only true for our own server.
set(NETPLAY_PAGE "${CMAKE_CURRENT_SOURCE_DIR}/../../relay/public" CACHE PATH "Where the page for phones is")
set(page_files "")
foreach(name index.html app.css app.js icon.png fonts/nunito-sans.woff2 fonts/OFL.txt)
  list(APPEND page_files "${NETPLAY_PAGE}/${name}")
endforeach()
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/page.cpp"
  COMMAND "${CMAKE_COMMAND}" "-DFROM=${NETPLAY_PAGE}" "-DTO=${CMAKE_CURRENT_BINARY_DIR}/page.cpp" -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/page.cmake"
  DEPENDS ${page_files} tools/page.cmake VERBATIM)
target_sources(netplay PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/page.cpp")

if(NETPLAY_SERVER)
  add_executable(roomserver tools/roomserver.cpp)
  target_link_libraries(roomserver PRIVATE netplay)
  # The inbox for problem reports, which only runs when it is asked for: "roomserver inbox".
  set(INBOX "${CMAKE_CURRENT_SOURCE_DIR}/../../server/inbox")
  if(NOT WIN32 AND EXISTS "${INBOX}/inbox.cpp")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/inbox_pages.cpp"
      COMMAND "${CMAKE_COMMAND}" -DINBOX=ON "-DFROM=${INBOX}/public" "-DTO=${CMAKE_CURRENT_BINARY_DIR}/inbox_pages.cpp" -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/page.cmake"
      DEPENDS "${INBOX}/public/index.html" "${INBOX}/public/inbox.css" "${INBOX}/public/inbox.js" "${INBOX}/public/page.js" "${INBOX}/public/reports.js" tools/page.cmake VERBATIM)
    target_sources(roomserver PRIVATE "${INBOX}/inbox.cpp" "${INBOX}/github.cpp" "${INBOX}/reports.cpp" "${INBOX}/text.cpp" "${CMAKE_CURRENT_BINARY_DIR}/inbox_pages.cpp")
    target_include_directories(roomserver PRIVATE src "${INBOX}")
    target_compile_definitions(roomserver PRIVATE SERVER_INBOX)
    if(NOT MSVC)
      target_compile_options(roomserver PRIVATE -Wall -Wextra)
      target_compile_definitions(roomserver PRIVATE _GLIBCXX_ASSERTIONS)
    endif()
  endif()
endif()

if(NETPLAY_TESTS)
  enable_testing()
  add_executable(netplay_tests tests/tests.cpp)
  target_link_libraries(netplay_tests PRIVATE netplay)
  target_include_directories(netplay_tests PRIVATE src)
  # One by one, so that "ctest --parallel" runs them side by side.
  foreach(test "protocol" "rooms" "sending" "phones" "longest room" "coming back" "return" "restart" "delivery" "features" "room list" "quiet" "match" "slow match" "drop out" "host leaves"
      "silence" "listening" "stalled" "connecting" "hostile input" "hostile server" "hostile list" "addresses" "page" "limits" "finishing up" "words" "too much data" "fair draws")
    string(REPLACE " " "_" name "netplay_${test}")
    add_test(NAME ${name} COMMAND netplay_tests ${test})
  endforeach()
endif()
