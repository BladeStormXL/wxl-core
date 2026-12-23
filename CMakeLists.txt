# SPDX-License-Identifier: GPL-3.0-or-later
# WarcraftXL: the runtime the 3.3.5a client (build 12340, 32-bit) loads, and the patcher that makes it load it. Its
# common part (no client address) is a static library; an x64 configure builds it with ExtensionHost.dll, the core for a
# 64-bit client.

cmake_minimum_required(VERSION 3.20)
project(WarcraftXL LANGUAGES CXX C) # C: MinHook
if(MINGW AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    enable_language(RC) # the programs' manifest
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(WxlDefaults)
include(WxlDeploy)
include(WxlManifest)

# The SDK: the installed package, or a working copy built alongside (WXL_SDK_DIR).
set(WXL_SDK_DIR "" CACHE PATH "wxl-sdk working copy to build with instead of the installed package")
if(WXL_SDK_DIR)
    add_subdirectory("${WXL_SDK_DIR}" wxl-sdk)
else()
    find_package(WarcraftXL 1.2 CONFIG REQUIRED)
endif()

# x86: the whole core, for the 32-bit client. x64: the common part and ExtensionHost.dll, for a 64-bit client.
wxl_target_arch(WXL_ARCH)
if(NOT WXL_ARCH)
    message(FATAL_ERROR "WarcraftXL targets x86 and x86-64 Windows: configure with one of the SDK's toolchain files "
                        "(build.sh --arch x86|x64).")
endif()

option(WXL_TESTS "Build the core's tests" ON)

if(WXL_ARCH STREQUAL "x86")
    add_subdirectory(deps) # MinHook: the hook engine is the 32-bit client's
endif()
add_subdirectory(src)
if(WXL_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
