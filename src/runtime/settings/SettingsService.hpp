// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.settings service: each extension's ini in its folder and OnSettingChanged.

#pragma once

#include <string>

namespace wxl::runtime::settings
{
    class Store;

    /// The store every extension's settings are in.
    Store& Shared();

    /// Publishes the service; before the extensions load.
    void Publish();

    /// Has `declared(ext)` called each time an extension has declared its settings: the host shows them where it
    /// can (the 32-bit client: the profiles and its Lua). One function; null for none.
    void OnDeclared(void (*declared)(const std::string& ext));
}
