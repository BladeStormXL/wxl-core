// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientLogin.hpp): the language it
// has chosen.

#pragma once

namespace
{
    /// The language of the client, to an extension of each stage; or of a client whose table ends before it.
    void Language(bool older)
    {
        if (older) g_api.struct_size = static_cast<uint32_t>(offsetof(ext_host_api, language));
        const auto said = [](const char* name, int atLoad) { return std::string(Export<const char* (*)(int)>(name, "Test_Language")(atLoad)); };
        const std::string chosen = older ? "" : "frFR";
        StageServed("served-a");
        StageServed("served-b", "before-archives");
        StageServed("served-c", "engine");
        CHECK(g_start(&g_api) == 1 && said("served-a", 1).empty() && said("served-a", 0).empty());
        char language[] = "frFR";
        g_clientLanguage = language;
        g_stage(1);
        CHECK(said("served-b", 1) == chosen && said("served-a", 0) == chosen && said("served-a", 1).empty());
        g_stage(2);
        CHECK(said("served-c", 1) == chosen);
        CHECK(OnThread([&] { CHECK(said("served-a", 0) == chosen); }));
        // A copy of the core's: what becomes of the client's own text does not matter.
        const char* const kept = Export<const char* (*)(int)>("served-a", "Test_Language")(0);
        std::memset(language, 'x', 4);
        g_clientLanguage = nullptr;
        g_api.language   = nullptr;
        Frames(1);
        CHECK(kept == chosen && said("served-c", 0) == chosen);
        g_stage(3);
        CHECK(kept == chosen);
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll) && !GetModuleHandleA("WarcraftXL64.dll"));
    }
}
