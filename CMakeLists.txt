# OpenClaw 原生壳。独立 GPL-3.0-or-later 组件，链接 BUI（GPL）。
#
# 用法：
#   cmake -S . -B build -DBUI_SOURCE_DIR=$HOME/BUI -DCMAKE_BUILD_TYPE=Release
#   cmake --build build -j 2
#
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.22)
project(openclaw-native C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT BUI_SOURCE_DIR)
  if(DEFINED ENV{BUI_SOURCE_DIR})
    set(BUI_SOURCE_DIR "$ENV{BUI_SOURCE_DIR}")
  else()
    set(BUI_SOURCE_DIR "$ENV{HOME}/BUI")
  endif()
endif()

if(NOT EXISTS "${BUI_SOURCE_DIR}/CMakeLists.txt")
  message(FATAL_ERROR
    "找不到 BUI：${BUI_SOURCE_DIR}\n"
    "先 git clone --depth 1 https://github.com/ppmpreetham/BUI.git，"
    "再用 -DBUI_SOURCE_DIR=... 指定。")
endif()

# 只编译 kit 本体：测试、示例、Python 绑定都不需要（BUI 的选项名以此为准）。
set(BUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUI_BUILD_PYTHON_BINDINGS OFF CACHE BOOL "" FORCE)

add_subdirectory("${BUI_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/bui" EXCLUDE_FROM_ALL)

add_executable(openclaw-native
  src/main.c
  src/ui.c
  src/font.c
  src/connection.c
  src/gateway.c
  src/logbuf.c
  src/process.c
  src/runtime.c
  src/runtime_ui.c
  src/ssh.c
  src/theme.c
  src/window_state.c
)

target_include_directories(openclaw-native PRIVATE
  "${BUI_SOURCE_DIR}/kit"
  "${BUI_SOURCE_DIR}/kit/intern"
  "${BUI_SOURCE_DIR}/GPU"
)

target_link_libraries(openclaw-native PRIVATE bui_kit m pthread dl)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(openclaw-native PRIVATE -Wall -Wextra)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(test_window_state
    tests/test_window_state.c
    src/window_state.c
  )
  target_include_directories(test_window_state PRIVATE src)
  target_compile_definitions(test_window_state PRIVATE _POSIX_C_SOURCE=200809L)
  add_test(NAME window_state COMMAND test_window_state)

  add_executable(test_connection
    tests/test_connection.c
    src/connection.c
  )
  target_include_directories(test_connection PRIVATE src)
  target_compile_definitions(test_connection PRIVATE _POSIX_C_SOURCE=200809L)
  target_compile_options(test_connection PRIVATE -Wall -Wextra)
  add_test(NAME connection COMMAND test_connection)

  add_executable(test_ui
    tests/test_ui.c
    src/ui.c
    src/runtime_ui.c
    src/logbuf.c
  )
  target_include_directories(test_ui PRIVATE
    src
    "${BUI_SOURCE_DIR}/kit"
    "${BUI_SOURCE_DIR}/kit/intern"
    "${BUI_SOURCE_DIR}/GPU"
  )
  target_link_libraries(test_ui PRIVATE bui_kit m pthread dl)
  add_test(NAME ui COMMAND test_ui)

  add_executable(test_process
    tests/test_process.c
    src/process.c
  )
  target_include_directories(test_process PRIVATE src)
  target_compile_definitions(test_process PRIVATE _POSIX_C_SOURCE=200809L)
  target_compile_options(test_process PRIVATE -Wall -Wextra)
  add_test(NAME process COMMAND test_process)

  add_executable(test_runtime
    tests/test_runtime.c
    src/runtime.c
    src/process.c
    src/logbuf.c
  )
  target_include_directories(test_runtime PRIVATE src)
  target_compile_definitions(test_runtime PRIVATE _POSIX_C_SOURCE=200809L)
  target_compile_options(test_runtime PRIVATE -Wall -Wextra)
  target_link_libraries(test_runtime PRIVATE pthread)
  add_test(NAME runtime COMMAND test_runtime)

  add_executable(test_ssh
    tests/test_ssh.c
    src/ssh.c
    src/process.c
    src/logbuf.c
    src/connection.c
  )
  target_include_directories(test_ssh PRIVATE src)
  target_compile_definitions(test_ssh PRIVATE _POSIX_C_SOURCE=200809L)
  target_compile_options(test_ssh PRIVATE -Wall -Wextra)
  target_link_libraries(test_ssh PRIVATE pthread)
  add_test(NAME ssh COMMAND test_ssh)

  add_executable(test_ssh_tunnel
    tests/test_ssh_tunnel.c
    src/ssh.c
    src/process.c
    src/logbuf.c
    src/connection.c
  )
  target_include_directories(test_ssh_tunnel PRIVATE src)
  target_compile_definitions(test_ssh_tunnel PRIVATE _POSIX_C_SOURCE=200809L)
  target_compile_options(test_ssh_tunnel PRIVATE -Wall -Wextra)
  target_link_libraries(test_ssh_tunnel PRIVATE pthread)
  add_test(NAME ssh_tunnel COMMAND test_ssh_tunnel)
endif()
