// SPDX-License-Identifier: GPL-3.0-or-later
// A 64-bit client's Lua behind the script functions of the settings sets (runtime/script/SettingsFunctions.hpp), over
// its "lua" and "interface" tables.
//
// The functions are registered as the core's own, so each call comes through the contained dispatch of LuaBridge.cpp:
// a script error raised by a push jumps to the client's protected call there. A set an extension registers is that
// extension's: its callbacks run as it under the owners' guard, and the set is taken back when the extension is
// disabled or ends, before anything could read it in a DLL that is gone. The sets made of the declared settings are
// the core's and stay.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/SettingsFunctions.hpp"
#include "runtime/settings/SettingsService.hpp"
#include "runtime/settings/SettingsSets.hpp"

#include <cstring>

namespace
{
    namespace lua = wxl::host::client::lua;
    namespace ls  = wxl::runtime::luasettings;

    const char* ToString(void* state, int index) { return lua::ToLString(state, index, nullptr); }
    void        PushString(void* state, const char* text) { lua::PushLString(state, text, std::strlen(text)); }

    const ls::Host g_host = {
        &lua::Top,     &lua::SetTop,      &lua::CheckStack, &lua::Type,  &lua::ToBoolean,   &lua::ToNumber, &ToString,
        &lua::PushNil, &lua::PushBoolean, &lua::PushNumber, &PushString, &lua::CreateTable, &lua::RawSet,
    };
}

namespace wxl::host
{
    bool PublishSettingsFunctions()
    {
        if (!client::g_lua || !client::g_interface) return false;
        ls::Bind(&g_host);
        runtime::owners::OnDisable("settings sets", &ls::TakeBack);
        runtime::settings::OnDeclared(&runtime::settings::PublishSet);
        bool added = true;
        for (uint32_t i = 0; i < ls::kFunctions; ++i)
            added = AddScriptFunction(ls::Functions()[i].name, ls::Functions()[i].fn) && added;
        // After each load of the game interface, a reload included; the glue screens have no chat.
        const int script = runtime::iface::Api()->AddScript(ls::kSlashName, ls::kSlashSource, WXL_INTERFACE_GAME,
                                                            WXL_INTERFACE_AFTER_LOAD);
        if (!added || script != WXL_OK) WLOG_WARN("lua: a script function of the settings or the /wxl script is not registered");
        return true;
    }
}
