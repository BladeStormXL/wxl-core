// SPDX-License-Identifier: GPL-3.0-or-later
// What a test finds in the log of the core it runs. A core built with the errors alone has few lines: a line it does not have is then
// no failure, unless it is one every build has, and the rest of each test runs on that core all the same. A build with every line
// checks every one.

#pragma once

#include "common/Log.hpp"

#include <cstddef>
#include <cstdio>
#include <string>

namespace logtext
{
    /// Whether every build has the line that holds `text`: an error, or one of those a build with the errors alone keeps. Told by the words
    /// here, for a line that is not there cannot say that it is one. So the tests watch the list: an error that one finds by its beginning, and
    /// that no word is for, fails it (Unlisted), where a build that has lost that line would let it be missing without a word. A piece from
    /// the middle of a line is not watched, for lines of any level have it: look for the beginning too.
    inline bool Listed(const std::string& text)
    {
        for (const char* mark : { "' is disabled", "' refused: ", "' faulted: ", "extensions: loaded '", "gets no table of entities", "registered a provider",
                                  "registered a transform", "hooks: no hook of", "let a script error out", "a script error was raised", "a script error in its arguments", "registered one ", "addons: the Load of an addon", ": no hook on ", "is not unloaded", "the client refused the security", "an access violation", "a C++ exception nothing caught" })
            if (text.find(mark) != std::string::npos) return true;
        return false;
    }
    inline bool Kept(const std::string& text) { return Listed(text) || wxl::log::kVerbose; }

    /// How many errors were found by a text that is not listed: none, at the end of a test.
    inline int& Unlisted()
    {
        static int count = 0;
        return count;
    }
    /// `at`: where the text was found.
    inline void Watch(const std::string& log, const std::string& text, size_t at)
    {
        if (at == std::string::npos || Listed(text)) return;
        const size_t end = log.rfind('\n', at), start = end == std::string::npos ? 0 : end + 1;
        // "[12:34:56] ERROR: " in the core's file, "wxl-core: error: " in the client's.
        if (!(at == start + 18 && !log.compare(start + 11, 7, "ERROR: ")) && !(at == start + 17 && !log.compare(start, 17, "wxl-core: error: "))) return;
        ++Unlisted();
        std::printf("FAIL an error that LogText.hpp has no words for: %s\n", text.c_str());
    }

    /// A line looked for. As a condition: it is there, or this build does not have it. `!`: it is not there.
    struct Found
    {
        bool found = false, kept = true;
             operator bool() const { return found || !kept; }
        bool operator!() const { return !found; }
    };

    /// How many times a text was found. Of one this build does not have, none is as many as is asked.
    struct Times
    {
        size_t count = 0;
        bool   kept  = true;
        template <class N>
        bool operator==(N n) const { return count == static_cast<size_t>(n) || (!kept && !count); }
        bool operator==(const Times& other) const { return count == other.count || (!kept && !count); }
        Times operator+(const Times& other) const { return { count + other.count, kept && other.kept }; }
        Times operator+(size_t more) const { return { count + more, kept }; }
    };

    inline Found Find(const std::string& log, const std::string& text)
    {
        const size_t at = log.find(text);
        Watch(log, text, at);
        return { at != std::string::npos, Kept(text) };
    }

    /// Whether `first` comes before `second`, both there.
    inline Found FindInOrder(const std::string& log, const std::string& first, const std::string& second)
    {
        const size_t a = log.find(first), b = log.find(second);
        const bool   both = a != std::string::npos && b != std::string::npos;
        return { both && a < b, both || (Kept(first) && Kept(second)) };
    }

    inline Times CountIn(const std::string& log, const std::string& text)
    {
        Times times{ 0, Kept(text) };
        Watch(log, text, log.find(text));
        for (size_t at = log.find(text); at != std::string::npos; at = log.find(text, at + 1)) ++times.count;
        return times;
    }
}
