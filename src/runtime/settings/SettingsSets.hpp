// SPDX-License-Identifier: GPL-3.0-or-later
// Each extension's declared settings as a WXL_SettingsSet named after it: what the script functions of the sets
// (runtime/script/SettingsFunctions.hpp) and, in the 32-bit client, the profiles reach them by.

#pragma once

#include <string>

namespace wxl::runtime::settings
{
    /// Registers (or refreshes) the extension's settings as a WXL_SettingsSet. The settings service calls it at each
    /// declaration (OnDeclared). The set is the core's own memory and reads the store: it stays for the session,
    /// also when the extension is disabled, as its settings stay in the store and in /wxl.
    void PublishSet(const std::string& ext);
}
