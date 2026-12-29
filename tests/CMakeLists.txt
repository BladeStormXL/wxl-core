# SPDX-License-Identifier: GPL-3.0-or-later
# ctest: Windows executables, run under wine from Linux (CMAKE_CROSSCOMPILING_EMULATOR).

# A folder of the 3.3.5a game's own table files ("<name>.dbc"), for the tests of wxl.dbc; none: over made files alone.
set(WXL_TEST_DBC_DIR "" CACHE PATH "A folder of .dbc files of the 3.3.5a client, for the tests of wxl.dbc")

# The test extensions never go into the client folder.
set(CLIENT_PATH "")

# Built for the SDK's version by Export, with the manifest wxl_add_extension writes.
wxl_add_extension(wxl-test-current
    SOURCES extensions/Current.cpp
    VERSION 7.0.1
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/current")

# Hand-written WXL_Query: one claiming a newer minor, one of another API version.
wxl_add_extension(wxl-test-newer
    SOURCES extensions/Newer.cpp
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/newer")
wxl_add_extension(wxl-test-old-api
    SOURCES extensions/OldApi.cpp
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/old-api")

add_executable(wxl-loader-test
    LoaderTest.cpp
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Loader.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Json.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Manifest.cpp")
target_include_directories(wxl-loader-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-loader-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-loader-test PRIVATE ${WXL_DEFS})
add_dependencies(wxl-loader-test wxl-test-current wxl-test-newer wxl-test-old-api)

add_test(NAME loader
         COMMAND wxl-loader-test "${CMAKE_CURRENT_BINARY_DIR}/built" "${CMAKE_CURRENT_BINARY_DIR}/scratch")

# --- the event bus ------------------------------------------------------------------------------
add_executable(wxl-bus-test
    BusTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/events/Event.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-bus-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-bus-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-bus-test PRIVATE ${WXL_DEFS})
add_test(NAME bus COMMAND wxl-bus-test)

# --- the settings store -------------------------------------------------------------------------
add_executable(wxl-settings-test
    SettingsTest.cpp
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Command.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Ini.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Store.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Value.cpp")
target_include_directories(wxl-settings-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-settings-test PRIVATE WarcraftXL::sdk)
target_compile_definitions(wxl-settings-test PRIVATE ${WXL_DEFS})
add_test(NAME settings COMMAND wxl-settings-test)

# --- the interface service's registry over a fake host: events, tables of names, who raises, the order around a load ---
add_executable(wxl-interface-test
    InterfaceTest.cpp
    "${PROJECT_SOURCE_DIR}/src/runtime/script/Interface.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-interface-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-interface-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-interface-test PRIVATE ${WXL_DEFS})
add_test(NAME interface COMMAND wxl-interface-test)

# --- the lua-values walk over a stand-in Lua: the order of keys, depth, limits, a list checked before it is pushed ---
add_executable(wxl-lua-values-test
    LuaValuesTest.cpp
    "${PROJECT_SOURCE_DIR}/src/runtime/script/LuaValues.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/script/Interface.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-lua-values-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
target_link_libraries(wxl-lua-values-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-lua-values-test PRIVATE ${WXL_DEFS})
add_test(NAME lua-values COMMAND wxl-lua-values-test)

# --- the net service: opcodes, owners, message framing, and who is called before a new character; a DLL that throws ---
wxl_add_extension(wxl-test-asks
    SOURCES extensions/Asks.cpp
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built-net/wxl-test-asks")
add_executable(wxl-net-test
    NetTest.cpp
    "${PROJECT_SOURCE_DIR}/src/runtime/net/Messages.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/net/NetService.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Services.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-net-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-net-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-net-test PRIVATE ${WXL_DEFS})
add_dependencies(wxl-net-test wxl-test-asks)
add_test(NAME net COMMAND wxl-net-test "$<TARGET_FILE:wxl-test-asks>")

# --- a host that links the common part: the stages called by hand, the SDK's examples without a hook or a client
# address loaded, events sent, an extension that faults and one that throws disabled while the host goes on, a DLL
# of the other architecture refused. The x86 core is the 32-bit client's DLL; this host is the x64 one.
if(NOT WXL_ARCH STREQUAL "x86")
    if(WXL_SDK_DIR)
        set(wxl_sdk_examples "${WXL_SDK_DIR}/examples")
    else()
        set(wxl_sdk_examples "${WarcraftXL_DIR}/../../../share/doc/wxl-sdk/examples")
    endif()
    set(host_built "${CMAKE_CURRENT_BINARY_DIR}/built-host")
    wxl_add_extension(wxl-events
        SOURCES "${wxl_sdk_examples}/events/src/Events.cpp"
        OUTPUT_DIRECTORY "${host_built}/wxl-events")
    wxl_add_extension(wxl-tally
        SOURCES "${wxl_sdk_examples}/service/src/Publish.cpp" "${wxl_sdk_examples}/service/src/Use.cpp"
        OUTPUT_DIRECTORY "${host_built}/wxl-tally")
    target_include_directories(wxl-tally PRIVATE "${wxl_sdk_examples}/service/include")
    wxl_add_extension(wxl-test-greets
        SOURCES extensions/host/Greets.cpp
        OUTPUT_DIRECTORY "${host_built}/wxl-test-greets")
    target_include_directories(wxl-test-greets PRIVATE "${wxl_sdk_examples}/settings/src")
    wxl_add_extension(wxl-test-crashes
        SOURCES extensions/host/Crashes.cpp
        OUTPUT_DIRECTORY "${host_built}/wxl-test-crashes")
    wxl_add_extension(wxl-test-raises
        SOURCES extensions/host/Raises.cpp
        OUTPUT_DIRECTORY "${host_built}/wxl-test-raises")

    add_executable(wxl-host-test HostTest.cpp)
    target_include_directories(wxl-host-test PRIVATE "${PROJECT_SOURCE_DIR}")
    target_link_libraries(wxl-host-test PRIVATE wxl_core_common)
    target_compile_definitions(wxl-host-test PRIVATE ${WXL_DEFS})
    add_dependencies(wxl-host-test wxl-events wxl-tally wxl-test-greets wxl-test-crashes wxl-test-raises wxl-test-current)
    add_test(NAME host
             COMMAND wxl-host-test "${host_built}" "${CMAKE_CURRENT_BINARY_DIR}/built/current"
                     "${CMAKE_CURRENT_BINARY_DIR}/scratch-host")

    # --- WarcraftXL64.dll itself, loaded by a stand-in for the client: its tables, a script state
    # whose errors are jumps, and the stages, frames and messages a client tells. One process for each start.
    if(WXL_ARCH STREQUAL "x64")
        set(client_built "${CMAKE_CURRENT_BINARY_DIR}/built-client")
        wxl_add_extension(wxl-test-scripted
            SOURCES extensions/host/Scripted.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-scripted")
        # wxl.ecs: an extension over the C table, and the SDK's example over the C++ one.
        wxl_add_extension(wxl-test-entities
            SOURCES extensions/host/Entities.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-entities")
        wxl_add_extension(wxl-ecs
            SOURCES "${wxl_sdk_examples}/ecs/src/Ecs.cpp"
            OUTPUT_DIRECTORY "${client_built}/wxl-ecs")
        # wxl.storage: an extension over the C table, and the SDK's example over the C++ one.
        wxl_add_extension(wxl-test-stored
            SOURCES extensions/host/Stored.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-stored")
        wxl_add_extension(wxl-storage
            SOURCES "${wxl_sdk_examples}/storage/src/Storage.cpp"
            OUTPUT_DIRECTORY "${client_built}/wxl-storage")
        # wxl.script: an extension over the C++ names, and the SDK's example, one source for both targets.
        wxl_add_extension(wxl-test-scripts
            SOURCES extensions/host/Scripts.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-scripts")
        wxl_add_extension(wxl-test-throwing
            SOURCES extensions/host/Throwing.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-throwing")
        wxl_add_extension(wxl-script
            SOURCES "${wxl_sdk_examples}/script/src/Script.cpp"
            OUTPUT_DIRECTORY "${client_built}/wxl-script")
        # wxl.xml: words over the C++ names.
        wxl_add_extension(wxl-test-worded
            SOURCES extensions/host/Worded.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-worded")
        # The files of wxl.xml: an extension over the C table, told by the test what to do.
        wxl_add_extension(wxl-test-filed
            SOURCES extensions/host/Filed.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-filed")
        # wxl.progress: an extension over the C table.
        wxl_add_extension(wxl-test-windowed
            SOURCES extensions/host/Windowed.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-windowed")
        # wxl.character-look: an extension over the C table, told by the test what to do.
        wxl_add_extension(wxl-test-looked
            SOURCES extensions/host/Looked.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-looked")
        # wxl.dbc: an extension over the C++ names.
        wxl_add_extension(wxl-test-tabled
            SOURCES extensions/host/Tabled.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-tabled")
        # wxl.drawing: an extension over the C table, told by the test and by scripts what to do, and the SDK's example.
        wxl_add_extension(wxl-test-drawn
            SOURCES extensions/host/Drawn.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-drawn")
        # An extension over any service of the core, told by the test what to do.
        wxl_add_extension(wxl-test-served
            SOURCES extensions/host/Served.cpp
            OUTPUT_DIRECTORY "${client_built}/wxl-test-served")
        wxl_add_extension(wxl-drawing
            SOURCES "${wxl_sdk_examples}/drawing/src/Drawing.cpp"
            OUTPUT_DIRECTORY "${client_built}/wxl-drawing")
        add_executable(wxl-client-stand-in ClientStandIn.cpp "${PROJECT_SOURCE_DIR}/src/runtime/dbc/Catalog.gen.cpp")
        target_include_directories(wxl-client-stand-in PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
        target_link_libraries(wxl-client-stand-in PRIVATE WarcraftXL::sdk)
        target_compile_definitions(wxl-client-stand-in PRIVATE ${WXL_DEFS})
        add_dependencies(wxl-client-stand-in WarcraftXL wxl-test-scripted wxl-test-entities wxl-ecs wxl-test-stored
                         wxl-storage wxl-test-worded wxl-test-filed wxl-test-scripts wxl-test-throwing wxl-script wxl-test-windowed
                         wxl-test-looked wxl-test-tabled wxl-test-drawn wxl-drawing wxl-test-served wxl-test-current)
        set(WXL_TEST_EXTENSION "" CACHE FILEPATH "An extension's DLL, its wxl.json beside it, for the extension-host-given test")
        set(WXL_TEST_LOOKS_EXTENSION "" CACHE FILEPATH
            "The DLL of wxl-protocol, its wxl.json beside it, for the extension-host-looks-given test")
        foreach(mode full lines lines-logless lines-tableless world world-closing world-stop world-left entities entities-stop entities-left
                     entities-client-fault refused missing older settings storage storage-end storage-older
                     storage-none storage-idle script script-older script-short script-globals script-throws progress
                     progress-none looks looks-none looks-short looks-given unload-fault client-fault xml xml-files xml-short
                     xml-moments dbc dbc-none dbc-given drawing drawing-longer drawing-first drawing-turnless drawing-maskless
                     drawing-effectless drawing-ownless drawing-animationless drawing-groupless drawing-textless
                     drawing-lookless drawing-scaleless drawing-startless drawing-cornerless drawing-short drawing-none
                     login login-older login-mouseless characters characters-end characters-endless characters-short characters-none
                     variables variables-any variables-anyless variables-short variables-none spells spells-short spells-none
                     tooltips tooltips-older tooltips-endless models models-older types types-older types-pastless
                     items items-held items-short items-none
                     sounds sounds-short sounds-none addons addons-older addons-none other-state other-state-older
                     stages stages-creation stages-blur stages-blurless stages-older
                     stages-short stages-none
                     amounts amounts-itemless amounts-pointless amounts-short amounts-none given)
            set(given_extension "${WXL_TEST_EXTENSION}")
            if(mode STREQUAL "looks-given")
                set(given_extension "${WXL_TEST_LOOKS_EXTENSION}")
            elseif(mode STREQUAL "dbc-given")
                set(given_extension "${WXL_TEST_DBC_DIR}")
            endif()
            add_test(NAME extension-host-${mode}
                     COMMAND wxl-client-stand-in ${mode} "$<TARGET_FILE:WarcraftXL>" "${client_built}"
                             "${CMAKE_CURRENT_BINARY_DIR}/built/current" "${CMAKE_CURRENT_BINARY_DIR}/scratch-client-${mode}"
                             "${given_extension}")
            set_tests_properties(extension-host-${mode} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
        endforeach()
    endif()

    # The tests below are the 32-bit client's: hooks, patches, the client's objects, its device, its archives.
    return()
endif()

# --- fault isolation: extensions that fault, throw or decline, through the real bus and chains ---
wxl_add_extension(wxl-test-faulty
    SOURCES extensions/Faulty.cpp
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/wxl-test-faulty")
wxl_add_extension(wxl-test-throws
    SOURCES extensions/Throws.cpp
    LINK WarcraftXL::game
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/wxl-test-throws")
wxl_add_extension(wxl-test-declines
    SOURCES extensions/Declines.cpp
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/wxl-test-declines")
wxl_add_extension(wxl-test-resident
    SOURCES extensions/Resident.cpp
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/built/wxl-test-resident")

add_executable(wxl-guard-test
    GuardTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/events/Event.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/hook/Hook.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Loader.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Json.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Manifest.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-guard-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/deps/minhook/include")
target_link_libraries(wxl-guard-test PRIVATE wxl_common WarcraftXL::sdk minhook)
target_compile_definitions(wxl-guard-test PRIVATE ${WXL_DEFS})
add_dependencies(wxl-guard-test wxl-test-faulty wxl-test-throws wxl-test-declines wxl-test-resident)
add_test(NAME guard COMMAND wxl-guard-test "${CMAKE_CURRENT_BINARY_DIR}/built")

# --- the thread freeze: detours enabled one address at a time under calling threads, both ways of finding them ---
add_executable(wxl-hook-freeze-test
    HookFreezeTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/hook/Hook.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-hook-freeze-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/deps/minhook/include")
target_link_libraries(wxl-hook-freeze-test PRIVATE wxl_common WarcraftXL::sdk minhook)
target_compile_definitions(wxl-hook-freeze-test PRIVATE ${WXL_DEFS})
add_test(NAME hook-freeze COMMAND wxl-hook-freeze-test)

# --- a pass that patches after the load is told in the log, one at load is not ------------------
add_executable(wxl-hook-late-test
    HookLateTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/hook/Hook.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-hook-late-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/deps/minhook/include")
target_link_libraries(wxl-hook-late-test PRIVATE wxl_common WarcraftXL::sdk minhook)
target_compile_definitions(wxl-hook-late-test PRIVATE ${WXL_DEFS})
add_test(NAME hook-late COMMAND wxl-hook-late-test)

# --- a detour's original from its attach on, before the jump is written --------------------------
add_executable(wxl-hook-link-test
    HookLinkTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/hook/Hook.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-hook-link-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/deps/minhook/include")
target_link_libraries(wxl-hook-link-test PRIVATE wxl_common WarcraftXL::sdk minhook)
target_compile_definitions(wxl-hook-link-test PRIVATE ${WXL_DEFS})
add_test(NAME hook-link COMMAND wxl-hook-link-test)

# --- the objects table over a fake object manager ----------------------------------------------
add_executable(wxl-objects-test ObjectsTest.cpp "${PROJECT_SOURCE_DIR}/src/runtime/objects/Objects.cpp")
target_include_directories(wxl-objects-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-objects-test PRIVATE WarcraftXL::sdk)
target_compile_definitions(wxl-objects-test PRIVATE ${WXL_DEFS})
add_test(NAME objects COMMAND wxl-objects-test)

# --- the progress window: top-left placement, updates, the cancel latch, Close ------------------
add_executable(wxl-progress-test ProgressTest.cpp "${PROJECT_SOURCE_DIR}/src/runtime/ui/ProgressDialog.cpp")
target_include_directories(wxl-progress-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-progress-test PRIVATE WarcraftXL::sdk comctl32 shell32)
target_compile_definitions(wxl-progress-test PRIVATE ${WXL_DEFS})
add_test(NAME progress COMMAND wxl-progress-test)
set_tests_properties(progress PROPERTIES SKIP_RETURN_CODE 77)

# --- the device line after a backend's create ----------------------------------------------------
add_executable(wxl-engine-device-line-test EngineDeviceLineTest.cpp)
target_include_directories(wxl-engine-device-line-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-engine-device-line-test PRIVATE WarcraftXL::sdk)
target_compile_definitions(wxl-engine-device-line-test PRIVATE ${WXL_DEFS})
add_test(NAME engine-device-line COMMAND wxl-engine-device-line-test)

# --- patches: checked, refused across owners, given back on disable -------------------------------
# The file is not named after the target: Windows asks for elevation before it runs a 32-bit program without a manifest
# whose file name holds "patch" (as "setup", "install" or "update"), and ctest then reports the test as not run.
add_executable(wxl-patch-test
    PatchTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/patch/Patch.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-patch-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-patch-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-patch-test PRIVATE ${WXL_DEFS})
set_target_properties(wxl-patch-test PROPERTIES OUTPUT_NAME wxl-code-bytes-test)
add_test(NAME patch COMMAND wxl-patch-test)

# --- device hooks: put back after the runtime writes the device's vtable back (BeginStateBlock); real device -----
add_executable(wxl-device-hooks-test DeviceHooksTest.cpp)
target_include_directories(wxl-device-hooks-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-device-hooks-test PRIVATE d3d9 user32)
add_test(NAME device-hooks COMMAND wxl-device-hooks-test)
set_tests_properties(device-hooks PROPERTIES SKIP_RETURN_CODE 77)

# --- the device's teardown: a live object keeps it, d3d9.dll pinned stays mapped ---------------
add_executable(wxl-device-lifetime-test DeviceLifetimeTest.cpp)
target_include_directories(wxl-device-lifetime-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-device-lifetime-test PRIVATE d3d9 user32)
add_test(NAME device-lifetime COMMAND wxl-device-lifetime-test)
set_tests_properties(device-lifetime PROPERTIES SKIP_RETURN_CODE 77)

# --- storage: names, the redirect/provider/transform order, the in-memory file handle ------------
add_executable(wxl-storage-test
    StorageTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/storage/ArchiveName.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/storage/Providers.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/storage/SyntheticFile.cpp")
target_include_directories(wxl-storage-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-storage-test PRIVATE WarcraftXL::sdk)
target_compile_definitions(wxl-storage-test PRIVATE ${WXL_DEFS})
add_test(NAME storage COMMAND wxl-storage-test)

# --- the game's tables over stores laid out as the client's: every column of the catalogue, records plain and packed ---
add_executable(wxl-dbc-test
    DbcTest.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/dbc/ClientRows.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/dbc/Stores.gen.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/dbc/Catalog.gen.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/dbc/Dbc.cpp")
target_include_directories(wxl-dbc-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
target_link_libraries(wxl-dbc-test PRIVATE WarcraftXL::sdk)
target_compile_definitions(wxl-dbc-test PRIVATE ${WXL_DEFS})
add_test(NAME dbc COMMAND wxl-dbc-test "${WXL_TEST_DBC_DIR}")

# --- the patch folders' listing on a real tree: names present and absent, changes seen, several threads ---
add_executable(wxl-folder-index-test FolderIndexTest.cpp "${PROJECT_SOURCE_DIR}/src/runtime/archives/FolderIndex.cpp")
target_include_directories(wxl-folder-index-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(wxl-folder-index-test PRIVATE ${WXL_DEFS})
add_test(NAME folder-index COMMAND wxl-folder-index-test)

# --- the patch archive limit: the handle table's cap, the alternate locales, the list cut in the client's order ---
add_executable(wxl-patch-archive-limit-test PatchArchiveLimitTest.cpp)
target_include_directories(wxl-patch-archive-limit-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(wxl-patch-archive-limit-test PRIVATE ${WXL_DEFS})
set_target_properties(wxl-patch-archive-limit-test PROPERTIES OUTPUT_NAME wxl-archive-limit-test)  # see wxl-patch-test
add_test(NAME patch-archive-limit COMMAND wxl-patch-archive-limit-test)

# --- bench: dispatch through the bus, hook chains, interceptors, signals, the settings walk; no allocation ---
add_executable(wxl-bench
    Bench.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/events/Event.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/hook/Hook.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/patch/Patch.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/HookPoints.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Api.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/ApiLowLevel.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Services.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Ini.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Store.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Value.cpp")
target_include_directories(wxl-bench PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/deps/minhook/include")
target_link_libraries(wxl-bench PRIVATE wxl_common WarcraftXL::sdk minhook)
target_compile_definitions(wxl-bench PRIVATE ${WXL_DEFS})
add_test(NAME bench COMMAND wxl-bench)

# The hook-point table is generated by the SDK from the atlas; with a working copy of the SDK and an
# atlas checkout (WXL_ATLAS_DIR), it must be what the generator gives.
find_program(WXL_LUAJIT luajit)
set(WXL_ATLAS_DIR "${WXL_SDK_DIR}/../atlas" CACHE PATH "The atlas checkout the SDK generates from")
if(WXL_SDK_DIR AND WXL_LUAJIT AND EXISTS "${WXL_SDK_DIR}/tools/offsets/gen.lua" AND EXISTS "${WXL_ATLAS_DIR}/atlas.lua")
    add_test(NAME hookpoints-generated
             COMMAND ${WXL_LUAJIT} "${WXL_SDK_DIR}/tools/offsets/gen.lua" --atlas "${WXL_ATLAS_DIR}"
                     --core "${PROJECT_SOURCE_DIR}" --check)
endif()

# --- wxl.script over the client's own Lua: the stock Wow.exe laid in the test, a script state made by its lua_newstate,
# the registry, the walk of tables and their seams linked in. Skipped without a Wow.exe (WXL_WOW_EXE).
wxl_add_stock_test(script-stock
    SOURCES ScriptStockTest.cpp
            "${PROJECT_SOURCE_DIR}/src/engine/script/LuaRegistry.cpp"
            "${PROJECT_SOURCE_DIR}/src/engine/script/LuaValuesSeams.cpp"
            "${PROJECT_SOURCE_DIR}/src/engine/script/ScriptSeams.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/script/Script.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/script/LuaValues.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/script/Interface.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp"
    LINK wxl_common WarcraftXL::game)
target_include_directories(script-stock PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
target_compile_definitions(script-stock PRIVATE ${WXL_DEFS})
set_tests_properties(script-stock PROPERTIES TIMEOUT 120)

# --- wxl.xml over the client's own Lua and the client's own code read where it stands: the registry of words, the
# script registry and their seams linked in, and a loader that makes the client's calls in the client's order.
# Skipped without a Wow.exe (WXL_WOW_EXE).
wxl_add_stock_test(xml-stock
    SOURCES XmlStockTest.cpp
            "${PROJECT_SOURCE_DIR}/src/engine/script/LuaRegistry.cpp"
            "${PROJECT_SOURCE_DIR}/src/engine/script/ScriptSeams.cpp"
            "${PROJECT_SOURCE_DIR}/src/engine/script/XmlFileSeams.cpp"
            "${PROJECT_SOURCE_DIR}/src/engine/script/XmlSeams.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/script/Script.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/script/LuaValues.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/script/Interface.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/xml/Files.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/xml/Names.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/xml/Xml.cpp"
            "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp"
    LINK wxl_common WarcraftXL::game)
target_include_directories(xml-stock PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
target_compile_definitions(xml-stock PRIVATE ${WXL_DEFS})
set_tests_properties(xml-stock PROPERTIES TIMEOUT 120)

# --- the seams: lifetimes, damage, death, names, chat, the script registry's taint and the interface service over
# fake hook points and object manager ---
add_executable(wxl-seams-test
    seams/Harness.cpp
    seams/LifetimeCheck.cpp
    seams/ThunkCheck.cpp
    seams/DamageCheck.cpp
    seams/UnitAndChatCheck.cpp
    seams/WorldCheck.cpp
    seams/ScriptTaintCheck.cpp
    seams/InterfaceCheck.cpp
    seams/LuaValuesCheck.cpp
    seams/FilesCheck.cpp
    seams/CharacterCreateCheck.cpp
    "${PROJECT_SOURCE_DIR}/src/client/CGObject_C/Lifetime.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/CGObject_C/LifetimeThunks.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/CGUnit_C/Damage.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/CGUnit_C/DamageArgs.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/CGUnit_C/DeathAndName.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/CGChat/Chat.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/CWorldScene/World.cpp"
    "${PROJECT_SOURCE_DIR}/src/client/ClientConnection/CharacterCreate.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/events/Event.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/script/LuaRegistry.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/script/InterfaceSeams.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/script/LuaValuesSeams.cpp"
    "${PROJECT_SOURCE_DIR}/src/engine/storage/FilesService.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/script/Interface.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/script/Script.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/script/LuaValues.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/objects/Objects.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/objects/Lifetime.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/net/Messages.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/net/NetService.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Services.cpp")
target_include_directories(wxl-seams-test PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
target_link_libraries(wxl-seams-test PRIVATE wxl_common WarcraftXL::game)
target_compile_definitions(wxl-seams-test PRIVATE ${WXL_DEFS})
# Loaded at the client's image base, unrelocated: its data then covers the client globals the seams read and the
# addresses of the client functions a check stands in for (seams/Harness.hpp), which nothing else of the process
# can take.
target_link_options(wxl-seams-test PRIVATE -Wl,--image-base,0x400000 -Wl,--disable-dynamicbase)
add_test(NAME seams COMMAND wxl-seams-test)
