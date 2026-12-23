// SPDX-License-Identifier: GPL-3.0-or-later
// The settings in the 32-bit client: each extension's as a WXL_SettingsSet (profiles, the client's Lua), /wxl in the chat.

#pragma once

#include <string>

namespace wxl::runtime::settings
{
    /// `/wxl` in the chat; once the script seams are up.
    void InstallInterface();

    /// Registers (or refreshes) the extension's settings as a WXL_SettingsSet, for the profiles and
    /// the client's Lua. The settings service calls it at each declaration (OnDeclared).
    void PublishSet(const std::string& ext);
}
