// SPDX-License-Identifier: GPL-3.0-or-later
// Modes of the stand-in for a 64-bit client (ClientStandIn.cpp, which includes this file once, after ClientStages.hpp): the files by their
// numbers, for a client that takes them from a storage, for one that takes them from archives, and for one that does not know them.

#pragma once

namespace
{
    enum class NumberedBy { Storage, Archives, Nobody };

    std::vector<std::string>   g_askedOf;                ///< each name the redirect and the provider of served-a got, "r " or "p " before it
    const WXL_FilesApi*        g_numbersApi  = nullptr;
    uint32_t                   g_askedInside = 0;        ///< what Number said inside the provider
    /// The names and the digits one extension takes for its own.
    int __cdecl RedirectDigits(const char* name, char* out, uint32_t size)
    {
        g_askedOf.push_back(std::string("r ") + name);
        const char* const to = !std::strcmp(name, "Icons\\Moved.blp") ? "500" : !std::strcmp(name, "700") ? "Icons\\One.blp" : nullptr;
        if (!to) return 0;
        std::snprintf(out, size, "%s", to);
        return 1;
    }
    int __cdecl ProvideDigits(const char* name, const WXL_ByteSink* sink)
    {
        g_askedOf.push_back(std::string("p ") + name);
        if (std::strcmp(name, "800") && std::strcmp(name, "Icons\\Made.blp")) return 0;
        if (g_numbersApi->structSize == sizeof *g_numbersApi) g_askedInside = g_numbersApi->Number("Icons\\One.blp");
        sink->Write(sink->ctx, name, static_cast<unsigned>(std::strlen(name)));
        return 1;
    }

    void Numbers(NumberedBy how)
    {
        const bool known = how != NumberedBy::Nobody, stored = how == NumberedBy::Storage;
        g_storage        = stored;
        if (!known)
        {
            g_knowsNumbers      = false;
            g_files.struct_size = static_cast<uint32_t>(offsetof(ext_files_api, number));
            void (*const trap)() = &Trap;
            std::memcpy(&g_files.number, &trap, sizeof trap);
        }
        Serve("items", g_itemsApi);
        for (const char* name : { "served-a", "served-b", "served-f" }) StageServed(name);
        g_archive["Icons\\One.blp"]   = "one";
        g_archive["Icons\\Plain.blp"] = "plain";
        g_archive["Icons\\Other.blp"] = "in another language";
        g_archive["007"]              = "agent";
        g_archive["600"]              = "a loose one";
        g_numbers = { { 500, "Icons\\One.blp" }, { 501, "Icons\\Gone.blp" }, { 502, "Icons\\Other.blp" }, { 4294967295u, "Icons\\One.blp" } };
        g_otherLanguage.insert("Icons\\Other.blp");
        CHECK(g_start(&g_api) == 1);
        const auto* const files   = Found<WXL_FilesApi>(WXL_FILES_API_NAME);
        const auto* const storage = Found<WXL_StorageApi>("wxl.storage");
        const auto* const items   = Found<WXL_ItemsApi>(WXL_ITEMS_API_NAME);
        CHECK(files && storage && items);
        if (!files || !storage || !items) return;
        g_numbersApi = files;
        CHECK(files->structSize == (known ? sizeof *files : offsetof(WXL_FilesApi, Number)) && !files->Number == !known && files->List &&
              files->ReadArchived);

        // Before the archives are open the client is not asked.
        if (known) CHECK(files->Number("Icons\\One.blp") == 0 && files->Number("500") == 0 && g_numberCalls == 0);
        g_stage(1);
        g_stage(2);

        const auto read = [&](const char* name, bool archived = false) {
            std::string        bytes;
            const WXL_ByteSink sink = { &bytes, [](void* to, const void* from, unsigned size) {
                                           static_cast<std::string*>(to)->assign(static_cast<const char*>(from), size);
                                       } };
            int said = -1;
            CHECK(As("served-b", [&] { said = (archived ? files->ReadArchived : files->Read)(name, 64, &sink); }));
            CHECK(said == (bytes.empty() ? WXL_E_NOT_FOUND : WXL_OK));
            return bytes;
        };
        const auto number = [&](const char* name) {
            uint32_t said = 77;
            CHECK(As("served-b", [&] { said = files->Number(name); }));
            return said;
        };

        // ---- digits where a path is taken: the file of that number, or a name as any other ----
        CHECK(read("500") == (known ? "one" : "") && read("4294967295") == (known ? "one" : "") && read("500", true) == (known ? "one" : ""));
        CHECK(read("501").empty() && read("502").empty() && read("503").empty() && read("007") == "agent" && read("600") == (known ? "" : "a loose one"));
        CHECK(read("Icons\\One.blp") == "one" && read("Icons\\Other.blp").empty());

        // ---- the number of a file ----
        if (known)
        {
            // With archives a name has no number that is known.
            CHECK(number("Icons\\One.blp") == (stored ? 500u : 0u));
            CHECK(number("500") == 500 && number("4294967295") == 4294967295u);
            // No such file, by name and by digits; one of another language only, both ways; one without a number; digits that are a name.
            for (const char* none : { "Icons\\None.blp", "501", "503", "Icons\\Other.blp", "502", "Icons\\Plain.blp", "0", "007", "4294967296" })
                CHECK(number(none) == 0);
            // Nothing to ask: the client is not entered.
            const int calls = g_numberCalls;
            CHECK(number(nullptr) == 0 && number("") == 0 && g_numberCalls == calls);
            // Any thread, two at once.
            CHECK(OnThread([&] {
                std::thread beside([&] { for (int i = 0; i < 200; ++i) CHECK(files->Number("500") == 500); });
                for (int i = 0; i < 200; ++i) CHECK(files->Number("500") == 500);
                beside.join();
            }));
            CHECK(!Logged("off the main thread"));

            // Inside the line of a tooltip the client refuses what is for its main thread: a read is not answered, this is.
            static int      s_read   = -1;
            static uint32_t s_number = 0;
            CHECK(As("served-b", [&] {
                CHECK(items->OnNameLine([](void*, uint32_t, char*, uint32_t, uint32_t*) -> int {
                          const WXL_ByteSink sink = { nullptr, [](void*, const void*, unsigned) {} };
                          s_read   = g_numbersApi->Read("500", 64, &sink);
                          s_number = g_numbersApi->Number("500");
                          return 0;
                      }, nullptr) == WXL_OK);
            }));
            char     line[1024] = "";
            uint32_t argb       = 0xFFFFFFFFu;
            if (g_itemLine) g_itemLine(25, line, sizeof line, &argb);
            CHECK(g_itemLine && s_read == WXL_E_DENIED && s_number == 500);

            // An extension that was stopped inside its own call is answered no more.
            uint32_t after = 77;
            As("served-f", [&] {
                files->List("Icons", [](void*, const char*, int) { *g_absent = 1; }, nullptr);
                after = files->Number("500");
            });
            CHECK(after == 0 && Logged("extensions: 'served-f' is disabled: an access violation"));
        }

        // ---- the redirects and the providers: what the client asks goes to them as it is, and digits come back from them ----
        CHECK(As("served-a", [&] { storage->RegisterClientRedirect(&RedirectDigits), storage->RegisterClientProvider(&ProvideDigits); }));
        const auto asked = [](auto&&... each) { return std::exchange(g_askedOf, {}) == std::vector<std::string>{ each... }; };
        g_askedOf.clear();
        // From a storage the digits; from archives the name they stand for, and the digits for a number without a name.
        const char* const five = known && !stored ? "Icons\\One.blp" : "500";
        CHECK(read("500") == (known ? "one" : "") && asked(std::string("r ") + five, std::string("p ") + five));
        CHECK(read("Icons\\Moved.blp") == (known ? "one" : "") && asked("r Icons\\Moved.blp", std::string("p ") + five));
        CHECK(read("700") == "one" && asked("r 700", "p Icons\\One.blp"));
        CHECK(read("800") == "800" && asked("r 800", "p 800"));
        CHECK(g_askedInside == (stored ? 500u : 0u)); // asked from inside, and it came back to neither
        CHECK(read("Icons\\Made.blp") == "Icons\\Made.blp" && asked("r Icons\\Made.blp", "p Icons\\Made.blp"));
        if (known)
        {
            // Number follows a redirect; a file that is provided has none, but digits answer themselves for one that is there.
            CHECK(number("Icons\\Moved.blp") == (stored ? 500u : 0u) && number("Icons\\Made.blp") == 0 && number("800") == 800 && number("801") == 0);
            g_askedOf.clear();
            uint32_t said = 0;
            CHECK(OnThread([&] { said = files->Number("800"); }) && said == 800 && asked("r 800", "p 800"));
        }

        g_stage(3);
        // The client is gone: it is not asked again.
        const int calls = g_numberCalls;
        PoisonTables();
        if (known) CHECK(files->Number("500") == 0 && g_numberCalls == calls);
        g_stop();
        CHECK(g_trapped == 0 && g_setWrong == 0 && FreeLibrary(g_dll));
    }
}
