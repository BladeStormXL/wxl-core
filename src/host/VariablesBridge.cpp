// SPDX-License-Identifier: GPL-3.0-or-later
// The wxl.variables service over a 64-bit client's "variables" table.
//
// The settings are the client's: it keeps them, writes them and says what a name may be, and a declaration is nobody's to take
// back. What can never be a setting is refused here with an answer of its own, since the client has one 0 for that and for a name
// that is taken.
//
// A change is told straight on, to each extension. One made inside such a notice is of another setting, since the client refuses
// one of the same: so nobody hears two changes of one setting in the wrong order. A change of any setting comes at a frame of the
// client, one after the other and never inside another.
//
// The client has a function of the host only while an extension listens, one for each of the two. An extension can end inside a call the
// client is in, so the function is taken back from the frame.

#include "host/Bridges.hpp"

#include "common/Log.hpp"
#include "host/ClientTables.hpp"
#include "host/Listeners.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/script/Interface.hpp"
#include "wxl/abi/Variables.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>

namespace
{
    namespace client = wxl::host::client;
    namespace cv     = wxl::host::client::variables;
    namespace owners = wxl::runtime::owners;

    static_assert(cv::kMachine == WXL_VARIABLE_MACHINE && cv::kAccount == WXL_VARIABLE_ACCOUNT && cv::kCharacter == WXL_VARIABLE_CHARACTER);
    static_assert(cv::kSet == WXL_VARIABLE_SET && cv::kRead == WXL_VARIABLE_READ && cv::kEnded == WXL_VARIABLE_ENDED);
    static_assert(cv::kMost == WXL_VARIABLES_MAX && cv::kNameMost == WXL_VARIABLE_MAX_NAME && cv::kNameAndValueMost == WXL_VARIABLE_MAX_NAME_AND_VALUE);

    bool                                    g_serving = false;
    wxl::host::Listeners<WXL_VariableFn>    g_listeners;
    wxl::host::Listeners<WXL_AnyVariableFn> g_anyListeners;
    bool                                    g_set = false, g_anySet = false; ///< whether the client has the function

    /// Whether the caller may go on: the main thread, an extension that runs.
    bool May(const char* what)
    {
        const char* const why = wxl::runtime::iface::Refusal();
        if (!why) return g_serving && owners::Running(owners::Current());
        WLOG_WARN("variables: %s called by '%s' %s: refused", what, owners::Name(owners::Current()), why);
        return false;
    }

    void OnClientChange(const char* name, const char* value, uint32_t why)
    {
        if (!g_serving || !name || !value) return;
        g_listeners.Each("WXL_VariableFn", [=](WXL_VariableFn fn, void* user) { fn(user, name, value, why); });
    }

    void OnClientAny(const char* name, const char* value)
    {
        if (!g_serving || !name || !value) return;
        g_anyListeners.Each("WXL_AnyVariableFn", [=](WXL_AnyVariableFn fn, void* user) { fn(user, name, value); });
    }

    void Sync()
    {
        if (g_listeners.Any() != g_set && cv::SetChanged(g_set ? nullptr : &OnClientChange)) g_set = !g_set;
        if (g_anyListeners.Any() != g_anySet && cv::SetAnyChanged(g_anySet ? nullptr : &OnClientAny)) g_anySet = !g_anySet;
    }

    /// The two texts as the core's own: one that cannot be read is the extension's fault, not the client's.
    struct Setting
    {
        std::string name, value;
        bool        good = false;

        Setting(const char* givenName, const char* givenValue)
        {
            if (!givenName || !givenValue) return;
            name.assign(givenName, strnlen(givenName, cv::kNameMost + 1));
            value.assign(givenValue, strnlen(givenValue, cv::kNameAndValueMost + 1));
            const auto fits = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.'; };
            good = !name.empty() && name.size() <= cv::kNameMost && name.size() + value.size() <= cv::kNameAndValueMost &&
                   std::all_of(name.begin(), name.end(), fits) && value.find_first_of("\"\r\n") == std::string::npos;
        }
    };

    int __cdecl Declare(const char* name, const char* value, uint32_t scope)
    {
        const Setting own(name, value);
        if (!own.good || scope < cv::kMachine || scope > cv::kCharacter) return WXL_E_INVALID_ARGUMENT;
        if (!May("Declare")) return WXL_E_DENIED;
        return cv::Declare(own.name.c_str(), own.value.c_str(), scope) ? WXL_OK : WXL_E_DENIED;
    }

    uint32_t __cdecl Get(const char* name, char* out, uint32_t size)
    {
        if (out && size) *out = 0;
        if (!name || !May("Get")) return 0;
        const std::string own    = name;
        const uint32_t    length = cv::Get(own.c_str(), nullptr, 0);
        if (!length || !out || !size) return length;
        std::string value(length, '\0');
        cv::Get(own.c_str(), value.data(), length + 1);
        const uint32_t kept = (std::min)(length, size - 1);
        std::memcpy(out, value.data(), kept);
        out[kept] = 0;
        return length;
    }

    int __cdecl Set(const char* name, const char* value)
    {
        const Setting own(name, value);
        if (!own.good) return WXL_E_INVALID_ARGUMENT;
        if (!May("Set")) return WXL_E_DENIED;
        return cv::Set(own.name.c_str(), own.value.c_str()) ? WXL_OK : WXL_E_DENIED;
    }

    int __cdecl OnChange(WXL_VariableFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnChange")) return WXL_E_DENIED;
        g_listeners.Add(owners::Current(), fn, user);
        Sync();
        return WXL_OK;
    }

    int __cdecl OnAnyChange(WXL_AnyVariableFn fn, void* user)
    {
        if (!fn) return WXL_E_INVALID_ARGUMENT;
        if (!May("OnAnyChange")) return WXL_E_DENIED;
        if (!cv::HasAny()) return WXL_E_UNSUPPORTED;
        g_anyListeners.Add(owners::Current(), fn, user);
        Sync();
        return WXL_OK;
    }

    const WXL_VariablesApi g_api = { sizeof(WXL_VariablesApi), WXL_VARIABLES_API_VERSION, &Declare, &Get, &Set, &OnChange, &OnAnyChange };
}

namespace wxl::host
{
    bool PublishVariables()
    {
        if (!client::g_variables) return false;
        g_serving = true;
        owners::OnDisable("setting listeners", [](owners::Id owner) { return g_listeners.Drop(owner); });
        owners::OnDisable("listeners of any setting", [](owners::Id owner) { return g_anyListeners.Drop(owner); });
        // It ends before OnAnyChange for a client that does not tell it: what an extension asks at its start.
        static WXL_VariablesApi table = g_api;
        if (!cv::HasAny()) table.structSize = offsetof(WXL_VariablesApi, OnAnyChange);
        runtime::extensions::PublishInterface(WXL_VARIABLES_API_NAME, WXL_VARIABLES_API_VERSION, &table);
        return true;
    }

    void VariablesFrame()
    {
        if (g_serving) Sync();
    }

    void WithdrawVariables()
    {
        if (!g_serving) return;
        g_listeners.Clear();
        g_anyListeners.Clear();
        Sync();
        g_serving = false;
    }
}
