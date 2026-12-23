// SPDX-License-Identifier: GPL-3.0-or-later
// Lua calls the script functions directly here, and the core does not know which extension registered a set: every
// set is the core's, its callbacks are called as they are and it stays for the session.

#include "engine/script/LuaSettings.hpp"

#include "engine/script/LuaRegistry.hpp"
#include "runtime/script/SettingsFunctions.hpp"
#include "wxl/game/Script.hpp"
#include "wxl/offsets/free/lua.hpp"

namespace
{
    namespace gs  = wxl::game::script;
    namespace off = wxl::offsets;
    namespace ls  = wxl::runtime::luasettings;

    /// lua_checkstack (0x0084DAB0).
    using CheckStackFn = int(__cdecl*)(void* state, int extra);

    int         Top(void* state) { return gs::ArgCount(state); }
    void        SetTop(void* state, int index) { gs::SetTop(state, index); }
    int         CheckStack(void* state, int extra) { return wxl::game::Native<CheckStackFn>(off::lua_checkstack)(state, extra); }
    int         Type(void* state, int index) { return gs::Type(state, index); }
    int         ToBoolean(void* state, int index) { return gs::ToBoolean(state, index) ? 1 : 0; }
    double      ToNumber(void* state, int index) { return gs::ToNumber(state, index); }
    const char* ToString(void* state, int index) { return gs::ToString(state, index); }
    void        PushNil(void* state) { gs::PushNil(state); }
    void        PushBoolean(void* state, int value) { gs::PushBoolean(state, value != 0); }
    void        PushNumber(void* state, double value) { gs::PushNumber(state, value); }
    void        PushString(void* state, const char* text) { gs::PushString(state, text); }
    void        CreateTable(void* state, int array, int records)
    {
        wxl::game::Native<off::lua_createtableFn>(off::lua_createtable)(state, array, records);
    }
    void RawSet(void* state, int table) { gs::RawSet(state, table); }

    const ls::Host g_host = {
        &Top,     &SetTop,      &CheckStack, &Type,       &ToBoolean,   &ToNumber, &ToString,
        &PushNil, &PushBoolean, &PushNumber, &PushString, &CreateTable, &RawSet,
    };
}

namespace wxl::script
{
    bool InstallSettingsFunctions()
    {
        ls::Bind(&g_host);
        bool added = true;
        for (uint32_t i = 0; i < ls::kSettingsFunctions; ++i)
            added = added && AddFunction(ls::Functions()[i].name, ls::Functions()[i].fn);
        return added;
    }

    bool InstallCommand()
    {
        bool added = true;
        for (uint32_t i = ls::kSettingsFunctions; i < ls::kFunctions; ++i)
            added = AddFunction(ls::Functions()[i].name, ls::Functions()[i].fn) && added;
        return AddChunk(ls::kSlashName, ls::kSlashSource) && added;
    }

    bool AddSettings(const WXL_SettingsSet* set) { return ls::Add(set, wxl::runtime::owners::kCore); }

    uint32_t               SettingsCount() { return ls::Count(); }
    const WXL_SettingsSet* SettingsAt(uint32_t index) { return ls::At(index); }
}
