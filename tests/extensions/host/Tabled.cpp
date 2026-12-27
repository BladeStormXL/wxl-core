// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension for a host that serves wxl.dbc: it asks for a table when it loads, before the client has read its own, and
// gives the test the service it found.

#include <wxl/Dbc.hpp>
#include <wxl/wxl.hpp>

using namespace wxl;

namespace
{
    Service<Dbc> dbc;
}

class Tabled : public Extension
{
    void OnStart() override
    {
        std::string why;
        const bool  opened = dbc && dbc->Open("Spell", &why);
        Log::Info("the service {}, Spell {}: {}", dbc ? "found" : "missing", opened ? "opened" : "refused", why);
    }
};
Export<Tabled> extension;

extern "C" WXL_EXPORT const WXL_DbcApi* Test_Dbc() { return dbc ? dbc->Table() : nullptr; }
