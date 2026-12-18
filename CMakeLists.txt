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
  src/gateway.c
  src/logbuf.c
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
endif()
