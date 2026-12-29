# SPDX-License-Identifier: GPL-3.0-or-later
# Project-wide settings: C++20, the static runtime, the common definitions.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# mingw-w64: Microsoft's keywords the code uses (__declspec, conventions on pointers), and the C++ runtime
# linked in statically: the DLL lives in the client's program, which has none of its DLLs beside it.
if(MINGW)
    add_compile_options(-fms-extensions)
    add_link_options(-static)
endif()

set(WXL_DEFS WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# Every binary at the build root.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
