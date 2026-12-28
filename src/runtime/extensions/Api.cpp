// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/extensions/Api.hpp"

#include "common/Log.hpp"
#include "engine/events/Event.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#if defined(WXL_ARCH_X86)
#include "runtime/extensions/ApiLowLevel.hpp"
#endif

#include <cstdarg>
#include <cstdio>

namespace wxl::runtime::extensions
{
    namespace
    {
        constexpr size_t kMaxLogLine = 1024;

        void __cdecl ApiLog(int level, const char* tag, const char* fmt, ...)
        {
            const int clamped = level < WXL_LOG_TRACE ? WXL_LOG_TRACE : level > WXL_LOG_ERROR ? WXL_LOG_ERROR : level;
            const log::Level severity = log::Level(clamped);
            // A build with the errors alone passes theirs alone, also of an extension that has every line.
            if (!log::kVerbose && severity < log::Level::Error) return;
            if (!fmt || !log::Enabled(severity)) return;

            // Formatted here, so a foreign format string never reaches the sink unbounded.
            char    line[kMaxLogLine];
            va_list args;
            va_start(args, fmt);
            std::vsnprintf(line, sizeof line, fmt, args);
            va_end(args);
            log::Write(severity, "%s: %s", tag ? tag : "extension", line);
        }

        int __cdecl ApiConnect(uint32_t event, WXL_Handle subject, int32_t priority, WXL_EventFn handler, void* user,
                               WXL_ReleaseFn release, WXL_Connection* out)
        {
            if (event < uint32_t(events::Event::Count))
                return events::Connect(events::Event(event), subject, priority, handler, user, release, out);
            WLOG_ERROR("extensions: '%s' connected to unknown event %u", owners::Name(owners::Current()), event);
            if (out) *out = WXL_Connection{};
            return WXL_E_INVALID_ARGUMENT;
        }

        int __cdecl ApiDisconnect(WXL_Connection connection) { return events::Disconnect(connection); }

        int __cdecl ApiConnected(WXL_Connection connection) { return events::Connected(connection); }

        void __cdecl ApiEmit(uint32_t event, const void* args)
        {
            if (event < uint32_t(events::Event::Count)) return events::EmitRaw(events::Event(event), args);
            WLOG_ERROR("extensions: emit of unknown event %u ignored", event);
        }

        uint32_t __cdecl ApiSelf() { return owners::Current(); }

        int __cdecl ApiRun(uint32_t self, void(__cdecl* fn)(void*), void* context)
        {
            if (!fn) return WXL_E_INVALID_ARGUMENT;
            if (!owners::Running(self)) return WXL_E_EXPIRED;
            return owners::Call(self, "an interceptor", fn, context) ? WXL_OK : WXL_E_EXPIRED;
        }

        void __cdecl ApiPublishInterface(const char* name, uint32_t version, void* iface)
        {
            PublishInterface(name, version, iface);
        }

        void* __cdecl ApiGetInterface(const char* name, uint32_t version) { return GetInterface(name, version); }

        /// The x86 table carries the detour and patch members, the 32-bit client's (ApiLowLevel.cpp); the
        /// x86-64 table has none.
        const WXL_Api g_api = {
            sizeof(WXL_Api),
            WXL_API_VERSION,
            &ApiLog,
            &ApiConnect,
            &ApiDisconnect,
            &ApiConnected,
            &ApiEmit,
#if defined(WXL_ARCH_X86)
            &lowlevel::HookAttach,
            &lowlevel::HookAttachByName,
            &lowlevel::InterceptAttach,
#endif
            &ApiSelf,
            &ApiRun,
            &ApiPublishInterface,
            &ApiGetInterface,
#if defined(WXL_ARCH_X86)
            &lowlevel::Patch,
            &lowlevel::HookAttachEx,
#endif
        };
    }

    const WXL_Api& Api() { return g_api; }
}
