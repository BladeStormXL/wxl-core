// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: declares the settings of the SDK's settings example and says
// what they hold, then again when one changes.

#include "GreeterSettings.settings.hpp"

#include "wxl/wxl.hpp"

using namespace wxl;

class Greets : public Extension
{
    Settings<GreeterSettings> settings;

    void OnStart() override
    {
        settings.Start();
        Log::Info("greets {} time(s), enabled {}", settings->Times, settings->Enabled);
    }

    void OnSettingChanged(const SettingChangedArgs& change) override
    {
        Log::Info("{} is now {}, {} time(s)", change.key, change.value, settings->Times);
    }
};

Export<Greets> extension;
