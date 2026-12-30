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

# --- a call that faults: what the host puts back, told, before its owner is disabled ---
add_executable(wxl-guard-test
    GuardTest.cpp
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp")
target_include_directories(wxl-guard-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-guard-test PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-guard-test PRIVATE ${WXL_DEFS})
add_test(NAME guard COMMAND wxl-guard-test "${CMAKE_CURRENT_BINARY_DIR}")

# --- bench: dispatch through the bus, signals, the settings walk; no allocation ---
add_executable(wxl-bench
    Bench.cpp
    "${PROJECT_SOURCE_DIR}/src/engine/events/Event.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/Owners.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Api.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/extensions/Services.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Ini.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Store.cpp"
    "${PROJECT_SOURCE_DIR}/src/runtime/settings/Value.cpp")
target_include_directories(wxl-bench PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(wxl-bench PRIVATE wxl_common WarcraftXL::sdk)
target_compile_definitions(wxl-bench PRIVATE ${WXL_DEFS})
add_test(NAME bench COMMAND wxl-bench)

# --- a host that links the common part: the stages called by hand, the SDK's examples loaded,
# events sent, an extension that faults and one that throws disabled while the host goes on, a DLL
# of another architecture refused.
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
# wxl.script: an extension over the C++ names, and the SDK's example.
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
# wxl.hooks: extensions over wxl::Hook, one source, told by the test what to do. The wxl.json of each asks for low_level, but that of d.
set(hooked_extensions "")
foreach(one a b c d e f)
    set(low_level true)
    if(one STREQUAL "d")
        set(low_level false)
    endif()
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/hooked-${one}.json" @ONLY CONTENT
         "{ \"manifest\": 1, \"permissions\": { \"low_level\": @low_level@ }, \"extension\": { \"id\": \"hooked-@one@\", \"version\": \"1.0.0\" } }\n")
    wxl_add_extension(hooked-${one}
        SOURCES extensions/host/Hooked.cpp
        MANIFEST "${CMAKE_CURRENT_BINARY_DIR}/hooked-${one}.json"
        OUTPUT_DIRECTORY "${client_built}/hooked-${one}")
    list(APPEND hooked_extensions hooked-${one})
endforeach()
wxl_add_extension(wxl-drawing
    SOURCES "${wxl_sdk_examples}/drawing/src/Drawing.cpp"
    OUTPUT_DIRECTORY "${client_built}/wxl-drawing")
add_executable(wxl-client-stand-in ClientStandIn.cpp "${PROJECT_SOURCE_DIR}/src/runtime/dbc/Catalog.gen.cpp")
target_include_directories(wxl-client-stand-in PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}")
target_link_libraries(wxl-client-stand-in PRIVATE WarcraftXL::sdk)
target_compile_definitions(wxl-client-stand-in PRIVATE ${WXL_DEFS})
add_dependencies(wxl-client-stand-in WarcraftXL wxl-test-scripted wxl-test-entities wxl-ecs wxl-test-stored
                 wxl-storage wxl-test-worded wxl-test-filed wxl-test-scripts wxl-test-throwing wxl-script wxl-test-windowed
                 wxl-test-looked wxl-test-tabled wxl-test-drawn wxl-drawing wxl-test-served ${hooked_extensions} wxl-test-current)
set(WXL_TEST_EXTENSION "" CACHE FILEPATH "An extension's DLL, its wxl.json beside it, for the extension-host-given test")
set(WXL_TEST_LOOKS_EXTENSION "" CACHE FILEPATH
    "The DLL of wxl-protocol, its wxl.json beside it, for the extension-host-looks-given test")
foreach(mode full lines lines-logless lines-tableless world world-closing world-stop world-left entities entities-stop entities-left
             entities-client-fault refused missing language language-older older settings storage storage-end storage-older
             storage-none storage-idle script script-older script-short script-globals script-throws progress
             progress-none looks looks-none looks-short looks-given unload-fault client-fault xml xml-files xml-alone xml-short
             xml-moments dbc dbc-none dbc-given drawing drawing-longer drawing-first drawing-turnless drawing-maskless
             drawing-effectless drawing-ownless drawing-animationless drawing-groupless drawing-textless
             drawing-lookless drawing-scaleless drawing-startless drawing-cornerless drawing-short drawing-none
             login login-older login-mouseless characters characters-end characters-endless characters-short characters-none
             variables variables-any variables-anyless variables-short variables-none spells spells-short spells-none
             given-spells given-spells-closing given-spells-older given-spells-short given-spells-none
             tooltips tooltips-older tooltips-endless models models-older types types-older types-pastless
             items items-held items-short items-none
             sounds sounds-short sounds-none addons addons-older addons-none hooks hooks-held hooks-left hooks-beside hooks-before hooks-old hooks-below hooks-guard hooks-guard-in hooks-ask hooks-idle
             hooks-short hooks-none other-state other-state-older
             stages stages-creation stages-blur stages-blurless stages-older
             stages-short stages-none numbers numbers-archives numbers-none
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
