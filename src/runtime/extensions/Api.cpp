// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/extensions/Api.hpp"

#include "common/Log.hpp"
#include "engine/events/Event.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Services.hpp"
#include "wxl/Common.hpp"

#include <atomic>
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
            const int size = std::vsnprintf(line, sizeof line, fmt, args);
            va_end(args);
            if (size >= static_cast<int>(sizeof line)) line[wxl::WholeCharacters(line, sizeof line - 1)] = '\0';
            log::Write(severity, "%s: %s", tag ? tag : "extension", line);
        }

        /// Whether an event ever comes. The rest are kept for their ids; an extension may raise one itself (Emit).
        bool Raised(events::Event event)
        {
            using events::Event;
            return event == Event::OnUpdate || event == Event::OnWorldEnter || event == Event::OnWorldLeave || event == Event::OnSettingChanged ||
                   event == Event::OnExtensionsLoaded;
        }

        int __cdecl ApiConnect(uint32_t event, WXL_Handle subject, int32_t priority, WXL_EventFn handler, void* user,
                               WXL_ReleaseFn release, WXL_Connection* out)
        {
            if (event < uint32_t(events::Event::Count))
            {
                if constexpr (log::kVerbose)
                    if (!Raised(events::Event(event)))
                        WLOG_WARN("extensions: '%s' listens to %s, which this core never raises", owners::Name(owners::Current()),
                                  events::Name(events::Event(event)));
                return events::Connect(events::Event(event), subject, priority, handler, user, release, out);
            }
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
            return owners::Call(self, "WXL_Api::Run", fn, context, { reinterpret_cast<const void*>(fn) }) ? WXL_OK : WXL_E_EXPIRED;
        }

        void __cdecl ApiPublishInterface(const char* name, uint32_t version, void* iface)
        {
            PublishInterface(name, version, iface);
        }

        void* __cdecl ApiGetInterface(const char* name, uint32_t version) { return GetInterface(name, version); }

        // Written once, before it is said to be there: any thread reads it.
        char              g_language[16] = "";
        std::atomic<bool> g_hasLanguage{ false };

        const char* __cdecl ApiLanguage() { return g_hasLanguage.load(std::memory_order_acquire) ? g_language : ""; }

        const WXL_Api g_api = {
            sizeof(WXL_Api),
            WXL_API_VERSION,
            &ApiLog,
            &ApiConnect,
            &ApiDisconnect,
            &ApiConnected,
            &ApiEmit,
            &ApiSelf,
            &ApiRun,
            &ApiPublishInterface,
            &ApiGetInterface,
            &ApiLanguage,
        };
    }

    const WXL_Api& Api() { return g_api; }

    void SetLanguage(const char* language)
    {
        if (!language || !*language || g_hasLanguage.load(std::memory_order_relaxed)) return;
        std::snprintf(g_language, sizeof g_language, "%s", language);
        g_hasLanguage.store(true, std::memory_order_release);
    }
}
