// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: counts ticks, and the third one writes through null.

#include "wxl/wxl.hpp"

using namespace wxl;

namespace
{
    int* volatile g_null = nullptr;
}

class Crashes : public Extension
{
    uint32_t ticks = 0;

    void OnUpdate(float, uint32_t) override
    {
        Log::Info("tick {}", ++ticks);
        if (ticks == 3) *g_null = 1;
    }
};

Export<Crashes> extension;
