// SPDX-License-Identifier: GPL-3.0-or-later
// The core's services over a 64-bit client's tables (ClientTables.hpp). Each publishes its service and answers
// true, or publishes nothing and answers false when the client lacks a table it stands on.

#pragma once

namespace wxl::host
{
    /// wxl.lua: over the "lua" and "interface" tables.
    bool PublishLua();
    /// wxl.interface: over the "interface" and "lua" tables.
    bool PublishInterface();
    /// The script functions of the settings sets, WXL_Command and /wxl: over the "lua" and "interface" tables.
    /// After PublishLua, before the first extension loads.
    bool PublishSettingsFunctions();
    /// A global script function of the core's own, called through the contained dispatch of wxl.lua.
    bool AddScriptFunction(const char* name, int (*fn)(void* state));
    /// wxl.lua-values: over the "lua" table.
    bool PublishLuaValues();
    /// wxl.net: over the "net" table.
    bool PublishNet();
    /// wxl.files: over the "files" table.
    bool PublishFiles();

    /// The archives are open: wxl.files answers from here on.
    void ArchivesOpen();

    /// Before the client's tables are let go: takes back every function given to them but the registered script
    /// functions, which answer nothing from then on, and has each service answer that it is not available.
    void WithdrawInterface();
    void WithdrawLuaValues();
    void WithdrawNet();
    /// wxl.files answers WXL_E_NOT_FOUND from here on.
    void ArchivesClosed();
}
