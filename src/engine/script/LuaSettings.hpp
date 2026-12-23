// SPDX-License-Identifier: GPL-3.0-or-later
// The 32-bit client's Lua behind the script functions of the settings sets (runtime/script/SettingsFunctions.hpp).

#pragma once

#include "wxl/abi/Lua.h"

namespace wxl::script
{
    /// Registers the WXL_Settings_* functions. After InstallSeams.
    bool InstallSettingsFunctions();

    /// Registers WXL_Command and the script that makes /wxl of it, run after every interface load.
    bool InstallCommand();

    /// Adds a settings set, or replaces the one of the same name; it must outlive the process. False
    /// for a bad set or a full table.
    bool AddSettings(const WXL_SettingsSet* set);

    /// The sets registered, in registration order.
    uint32_t SettingsCount();
    const WXL_SettingsSet* SettingsAt(uint32_t index);
}
