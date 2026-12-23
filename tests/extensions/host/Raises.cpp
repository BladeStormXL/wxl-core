// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: its second tick throws a C++ exception nothing catches.

#include "wxl/wxl.hpp"

#include <stdexcept>

using namespace wxl;

class Raises : public Extension
{
    uint32_t ticks = 0;

    void OnUpdate(float, uint32_t) override
    {
        if (++ticks == 2) throw std::runtime_error("second tick");
    }
};

Export<Raises> extension;
