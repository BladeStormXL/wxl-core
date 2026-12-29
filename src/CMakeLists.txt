# SPDX-License-Identifier: GPL-3.0-or-later
# The common part of the core, a static library, then WarcraftXL64.dll, which a 64-bit client loads by itself.

# src/common (log, config), which the tests compile in too.
file(GLOB WXL_COMMON_SRC CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/common/*.cpp")
add_library(wxl_common OBJECT ${WXL_COMMON_SRC})
target_include_directories(wxl_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(wxl_common PUBLIC WarcraftXL::sdk)
target_compile_definitions(wxl_common PRIVATE ${WXL_DEFS})

# The common part: the log and the configuration, the owners and their guard, the event bus, the manifest and its
# JSON, the loader and its stages, the services, the WXL_Api table, the settings store and service, the interface
# service's registry, the net service's table, the names and columns of wxl.dbc. A host that links it calls the load
# stages itself (runtime/extensions/Extensions.hpp).
set(WXL_CORE_COMMON_SRC
    engine/events/Event.cpp
    runtime/Owners.cpp
    runtime/dbc/Catalog.gen.cpp
    runtime/dbc/Dbc.cpp
    runtime/extensions/Api.cpp
    runtime/extensions/Extensions.cpp
    runtime/extensions/Json.cpp
    runtime/extensions/Loader.cpp
    runtime/extensions/Manifest.cpp
    runtime/extensions/Services.cpp
    runtime/net/Messages.cpp
    runtime/net/NetService.cpp
    runtime/script/Interface.cpp
    runtime/script/LuaValues.cpp
    runtime/script/Script.cpp
    runtime/script/SettingsFunctions.cpp
    runtime/xml/Files.cpp
    runtime/xml/Names.cpp
    runtime/xml/Xml.cpp
    runtime/settings/Command.cpp
    runtime/settings/Ini.cpp
    runtime/settings/SettingsService.cpp
    runtime/settings/SettingsSets.cpp
    runtime/settings/Store.cpp
    runtime/settings/Value.cpp)
list(TRANSFORM WXL_CORE_COMMON_SRC PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
add_library(wxl_core_common STATIC ${WXL_CORE_COMMON_SRC} $<TARGET_OBJECTS:wxl_common>)
set_target_properties(wxl_core_common PROPERTIES OUTPUT_NAME "wxl-core-common")
target_include_directories(wxl_core_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(wxl_core_common PUBLIC WarcraftXL::sdk)
target_compile_definitions(wxl_core_common PRIVATE ${WXL_DEFS})

# WarcraftXL64.dll: the common part behind the tables a 64-bit client gives the DLL it loads (host/).
file(GLOB WXL_HOST_SRC CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/host/*.cpp")
add_library(WarcraftXL SHARED ${WXL_HOST_SRC})
set_target_properties(WarcraftXL PROPERTIES OUTPUT_NAME "WarcraftXL64" PREFIX "")
target_link_libraries(WarcraftXL PRIVATE wxl_core_common)
target_compile_definitions(WarcraftXL PRIVATE ${WXL_DEFS})
