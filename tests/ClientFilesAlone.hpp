// SPDX-License-Identifier: GPL-3.0-or-later
// A mode of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientLogin.hpp): the two kinds of
// files of wxl.xml, each heard without the other. The client is given a function for a kind only while somebody hears it.

#pragma once

namespace
{
    void FilesAlone()
    {
        StageServed("served-a");
        StageServed("served-b");
        CHECK(g_start(&g_api) == 1 && !g_onParsed && !g_onSource);
        const auto* const xml = Found<WXL_XmlApi>(WXL_XML_API_NAME);
        CHECK(xml);
        if (!xml) return;
        static int files = 0, sources = 0;
        CHECK(As("served-a", [&] { CHECK(xml->OnFile([](WXL_XmlFile*) { ++files; }, nullptr) == WXL_OK); }));
        CHECK(g_onParsed && !g_onSource);
        CHECK(!As("served-a", [] { *g_absent = 1; }) && !g_onParsed && !g_onSource);
        CHECK(As("served-b", [&] { CHECK(xml->OnSource([](WXL_XmlSource*) { ++sources; }, nullptr) == WXL_OK); }));
        CHECK(!g_onParsed && g_onSource);
        const char* other = nullptr;
        size_t      size  = 0;
        AsClient([&] { g_onSource("Interface\\AddOns\\One\\Main.lua", "x = 1", 5, &other, &size); });
        CHECK(sources == 1 && files == 0 && !other);
        g_stage(3);
        CHECK(!g_onParsed && !g_onSource);
        g_stop();
        CHECK(g_trapped == 0 && FreeLibrary(g_dll));
    }
}
