# SPDX-License-Identifier: GPL-3.0-or-later
# wxl_as_invoker(<target>): gives a program the manifest that asks for no elevation. Windows takes a program
# without a manifest for an installer when its name holds "patch", "setup" or "update", and asks for elevation
# before it starts; the mingw-w64 linker writes no manifest of its own.

function(wxl_as_invoker target)
    if(NOT MINGW)
        return()
    endif()
    set(rc "${CMAKE_BINARY_DIR}/AsInvoker.rc")
    if(NOT EXISTS "${rc}")
        # 1 is the manifest's resource id for a program, 24 its type (RT_MANIFEST).
        file(WRITE "${rc}" "1 24 \"${PROJECT_SOURCE_DIR}/cmake/AsInvoker.manifest\"\n")
    endif()
    target_sources(${target} PRIVATE "${rc}")
endfunction()
