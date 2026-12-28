// SPDX-License-Identifier: GPL-3.0-or-later
// The leveled log of each binary (the DLL and the patcher each have their own).

#pragma once

#include "wxl/abi/Common.h"

#include <cstdint>

// 1: every line is compiled; 0: the errors alone, and the few of WLOG_KEPT. The build type says it (NDEBUG: 0), and the CMake
// option WXL_LOG_VERBOSE, ON or OFF, says otherwise. The core of the 32-bit client has every line in any build.
#if defined(WXL_ARCH_X86)
#define WXL_CORE_LOG_VERBOSE 1
#elif defined(WXL_LOG_VERBOSE)
#define WXL_CORE_LOG_VERBOSE WXL_LOG_VERBOSE
#elif defined(NDEBUG)
#define WXL_CORE_LOG_VERBOSE 0
#else
#define WXL_CORE_LOG_VERBOSE 1
#endif

/// Which lines are compiled: kVerbose. Runtime threshold: WXL_LOG_LEVEL (trace|debug|info|warn|error|off, or 0-5), Info by default; a
/// line below it costs one atomic load. Every line is flushed as it is written, so a crash loses none;
/// WXL_LOG_FLUSH=0 flushes Warn and above at once and the rest every 64 lines.
namespace wxl::log
{
    /// Whether the lines below Error are compiled: `if constexpr` around what is counted for a line only.
    constexpr bool kVerbose = WXL_CORE_LOG_VERBOSE != 0;

    enum class Level : uint8_t
    {
        Trace = 0, ///< per item, for one bug hunt
        Debug = 1, ///< per event (per model, per open)
        Info  = 2, ///< startup summaries, one-shot confirmations
        Warn  = 3, ///< unexpected but survivable
        Error = 4, ///< something does not work
        Off   = 5, ///< a threshold only: nothing is written
    };

    /// Opens the file sink (truncated: one file per session), once.
    void Open(const char* path);

    /// The same with `relative` under the folder of the program's exe, wherever the program was started from; under
    /// the current folder when that one cannot be named or written. Loads nothing: good under the loader lock.
    void OpenBesideExe(const char* relative);

    /// Writes to the console too (command-line tools): Warn and above to stderr, the rest to stdout.
    void EnableConsole(const char* prefix);

    /// Whether a line at `level` would be written; the WLOG_* macros format nothing otherwise.
    bool Enabled(Level level);

    /// One line; thread-safe.
    void Write(Level level, const char* fmt, ...);

#if !defined(WXL_ARCH_X86)
    /// For a host whose client keeps a log of its own: each line is given to `fn`, without its time, before the file and the
    /// console; true says it was taken, and it goes nowhere else. Any thread, two at once. Null: none.
    void SetTaker(bool (*fn)(Level level, const char* line));

    /// Opens the file sink at the first Error nobody took, not before; a lesser line does not open it and is lost.
    void OpenAtError(const char* path);
#endif

    /// Writes `last` as an Info line, flushes and closes the file sink (process exit). Skipped when a
    /// thread ended while holding the log, so it never blocks the exit.
    void Close(const char* last);
}

#define WXL_LOG_AT(lvl, ...) \
    do { if (::wxl::log::Enabled(lvl)) ::wxl::log::Write(lvl, __VA_ARGS__); } while (0)

// A line this build does not have: its arguments are checked by the compiler, never evaluated.
#define WXL_LOG_NOT(lvl, ...) \
    do { if constexpr (false) ::wxl::log::Write(lvl, __VA_ARGS__); } while (0)

// Trace is for a build without NDEBUG, whatever the option says.
#if WXL_CORE_LOG_VERBOSE && !defined(NDEBUG)
#  define WLOG_TRACE(...) WXL_LOG_AT(::wxl::log::Level::Trace, __VA_ARGS__)
#else
#  define WLOG_TRACE(...) WXL_LOG_NOT(::wxl::log::Level::Trace, __VA_ARGS__)
#endif

#if WXL_CORE_LOG_VERBOSE
#  define WLOG_DEBUG(...) WXL_LOG_AT(::wxl::log::Level::Debug, __VA_ARGS__)
#  define WLOG_INFO(...)  WXL_LOG_AT(::wxl::log::Level::Info,  __VA_ARGS__)
#  define WLOG_WARN(...)  WXL_LOG_AT(::wxl::log::Level::Warn,  __VA_ARGS__)
#else
#  define WLOG_DEBUG(...) WXL_LOG_NOT(::wxl::log::Level::Debug, __VA_ARGS__)
#  define WLOG_INFO(...)  WXL_LOG_NOT(::wxl::log::Level::Info,  __VA_ARGS__)
#  define WLOG_WARN(...)  WXL_LOG_NOT(::wxl::log::Level::Warn,  __VA_ARGS__)
#endif

#define WLOG_ERROR(...) WXL_LOG_AT(::wxl::log::Level::Error, __VA_ARGS__)

/// An info line every build has: what runs, for a report of the client that shows the last lines of its log.
#define WLOG_KEPT(...)  WXL_LOG_AT(::wxl::log::Level::Info, __VA_ARGS__)

/// An info line the first time this call site runs.
#define WLOG_INFO_ONCE(...)                                                                        \
    do                                                                                             \
    {                                                                                              \
        if constexpr (::wxl::log::kVerbose)                                                        \
        {                                                                                          \
            static bool wxl_logged = false;                                                        \
            if (!wxl_logged)                                                                       \
            {                                                                                      \
                wxl_logged = true;                                                                 \
                WLOG_INFO(__VA_ARGS__);                                                            \
            }                                                                                      \
        }                                                                                          \
    } while (0)
