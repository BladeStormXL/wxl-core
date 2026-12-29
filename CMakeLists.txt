# SPDX-License-Identifier: GPL-3.0-or-later
# WarcraftXL: the runtime a 64-bit client of the 3.3.5a game (build 12340) loads, WarcraftXL64.dll. Its common part is a
# static library a host may link by itself.

cmake_minimum_required(VERSION 3.20)
project(WarcraftXL LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(WxlDefaults)

# The SDK: the installed package, or a working copy built alongside (WXL_SDK_DIR).
set(WXL_SDK_DIR "" CACHE PATH "wxl-sdk working copy to build with instead of the installed package")
if(WXL_SDK_DIR)
    add_subdirectory("${WXL_SDK_DIR}" wxl-sdk)
else()
    find_package(WarcraftXL 1.2 CONFIG REQUIRED)
endif()

wxl_target_arch(WXL_ARCH)
if(NOT WXL_ARCH)
    message(FATAL_ERROR "WarcraftXL targets 64-bit Windows alone: configure with an x86-64 toolchain (the SDK's "
                        "cmake/toolchain/mingw-x86_64.cmake; build.sh passes it).")
endif()

option(WXL_TESTS "Build the core's tests" ON)

add_subdirectory(src)
if(WXL_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
