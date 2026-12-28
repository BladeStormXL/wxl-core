// SPDX-License-Identifier: GPL-3.0-or-later
// wxl-host-test <built> <current> <scratch>: a host that links the common part of the core and calls the load stages
// itself. It loads the SDK's examples that hold no hook and no client address, sends them events, sees an extension
// that faults and one that throws disabled while it goes on, and refuses a DLL of the other architecture.

#include "common/Log.hpp"
#include "engine/events/Event.hpp"
#include "runtime/Owners.hpp"
#include "runtime/extensions/Api.hpp"
#include "runtime/extensions/Extensions.hpp"
#include "runtime/extensions/Manifest.hpp"
#include "runtime/extensions/Services.hpp"
#include "runtime/settings/SettingsService.hpp"
#include "runtime/settings/Store.hpp"
#include "tests/LogText.hpp"

#include "wxl/abi/Plugin.h"
#include "wxl/abi/Settings.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    int g_failures = 0;
#define CHECK(cond) do { if (cond) {} else { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

    namespace ev     = wxl::events;
    namespace ext    = wxl::runtime::extensions;
    namespace mf     = wxl::runtime::manifest;
    namespace owners = wxl::runtime::owners;

    std::string g_built, g_current, g_root;

    std::string ReadFile(const std::string& path)
    {
        std::ifstream     f(path, std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        return s.str();
    }

    /// The core's log so far.
    std::string Log() { return ReadFile(g_root + "\\Logs\\wxl-core.log"); }

    /// The lines of the extensions are theirs: they are built as the core is.
    logtext::Found Logged(const std::string& text) { return logtext::Find(Log(), text); }

    /// Stages Extensions\<name>\<name>.dll from `dll`, with `manifest` as its wxl.json.
    void Stage(const std::string& name, const std::string& dll, const std::string& manifest)
    {
        const std::string dir = g_root + "\\Extensions\\" + name;
        CreateDirectoryA(dir.c_str(), nullptr);
        CHECK(CopyFileA(dll.c_str(), (dir + "\\" + name + ".dll").c_str(), FALSE));
        std::ofstream f(dir + "\\wxl.json", std::ios::binary | std::ios::trunc);
        f << manifest;
    }

    /// Stages an extension as its build left it: its DLL and the manifest wxl_add_extension wrote.
    void StageBuilt(const std::string& name)
    {
        const std::string manifest = ReadFile(g_built + "\\" + name + "\\wxl.json");
        CHECK(mf::Parse(manifest).arch == mf::CoreArch());
        Stage(name, g_built + "\\" + name + "\\" + name + ".dll", manifest);
    }

    std::string Manifest(const std::string& extra)
    {
        return "{ \"manifest\": 1, \"extension\": { \"abi\": \"" + std::to_string(WXL_SDK_VERSION_MAJOR) + "." +
               std::to_string(WXL_SDK_VERSION_MINOR) + "\"" + extra + " } }";
    }

    owners::Id OwnerOf(const char* name)
    {
        for (owners::Id id = 1; std::strcmp(owners::Name(id), "?") != 0; ++id)
            if (std::strcmp(owners::Name(id), name) == 0) return id;
        return owners::kCore;
    }

    // What the host asked of its own seams, in order.
    std::string g_seams;
    void ExtensionLoading() { g_seams += "<"; }
    void ExtensionLoaded(const char*) { g_seams += ">"; }
    void StageLoaded(bool last) { g_seams += last ? "E" : "s"; }
    void LoadDone() { g_seams += "."; }

    // A handler of the host itself, after the extensions': still called on the emit an extension faults in.
    uint32_t g_hostTicks = 0;
    void __cdecl HostTick(void*, const void*) { ++g_hostTicks; }

    uint32_t g_extensionsLoaded = 0;
    void __cdecl HostLoaded(void*, const void* args)
    {
        g_extensionsLoaded = static_cast<const ev::ExtensionsLoadedArgs*>(args)->loaded;
    }

    void Tick(uint32_t timeMs)
    {
        const ev::UpdateArgs update{ 0.016f, timeMs };
        ev::Emit<ev::Event::OnUpdate>(update);
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 4)
    {
        std::printf("usage: wxl-host-test <built> <current> <scratch>\n");
        return 2;
    }
    g_built   = argv[1];
    g_current = argv[2];
    g_root    = argv[3];
    for (std::string* s : { &g_built, &g_current, &g_root })
        for (char& c : *s)
            if (c == '/') c = '\\';

    // The host's folder: Extensions\ and Logs\ under it, as under the game's.
    CreateDirectoryA(g_root.c_str(), nullptr);
    CreateDirectoryA((g_root + "\\Extensions").c_str(), nullptr);
    CreateDirectoryA((g_root + "\\Logs").c_str(), nullptr);
    CHECK(SetCurrentDirectoryA(g_root.c_str()));
    DeleteFileA("Extensions\\wxl-test-greets\\wxl-test-greets.ini");

    const std::string mine = mf::CoreArch(), other = mine == "x86" ? "x64" : "x86";
    const std::string currentDll = g_current + "\\wxl-test-current.dll";
    for (const char* name : { "wxl-events", "wxl-tally", "wxl-test-greets", "wxl-test-crashes", "wxl-test-raises" })
        StageBuilt(name);
    // The same DLL three more times, each named after its folder: at the startup stage, under a manifest of the
    // other architecture, and under one that names none (an x86 DLL's).
    Stage("early", currentDll, Manifest(", \"arch\": \"" + mine + "\", \"load\": \"startup\""));
    Stage("other-arch", currentDll, Manifest(", \"arch\": \"" + other + "\""));
    Stage("unnamed-arch", currentDll, Manifest(""));

    wxl::log::Open("Logs\\wxl-core.log");

    // A line this build does not have evaluates nothing of its own.
    int counted = 0;
    WLOG_INFO("a line %d", ++counted);
    WLOG_WARN("a warning %d", ++counted);
    CHECK(counted == (wxl::log::kVerbose ? 2 : 0));
    WLOG_KEPT("a kept line %d", ++counted);
    WLOG_ERROR("an error %d", ++counted);
    CHECK(counted == (wxl::log::kVerbose ? 4 : 2) && Log().find("an error ") != std::string::npos && Log().find("a kept line ") != std::string::npos);
    ev::Subscribe(ev::Event::OnExtensionsLoaded, &HostLoaded, nullptr);

    // What a host does, in order: its seams if it has any, Install, then each stage where its startup reaches it.
    ext::SetHost(ext::Host{ &ExtensionLoading, &ExtensionLoaded, &StageLoaded, &LoadDone });
    ext::Install();

    ext::LoadStartup();
    CHECK(OwnerOf("early") != owners::kCore);
    CHECK(OwnerOf("wxl-events") == owners::kCore);
    CHECK(Logged("extensions: 1 loaded at startup"));
    CHECK(g_seams == "<>s");

    ext::LoadBeforeArchives();
    CHECK(g_seams == "<>ss" && g_extensionsLoaded == 0);

    ext::LoadEngine();
    const owners::Id events = OwnerOf("wxl-events"), tally = OwnerOf("wxl-tally"), greets = OwnerOf("wxl-test-greets");
    const owners::Id crashes = OwnerOf("wxl-test-crashes"), raises = OwnerOf("wxl-test-raises");
    CHECK(events && tally && greets && crashes && raises);
    CHECK(Logged("extensions: 5 loaded at engine start"));
    CHECK(g_extensionsLoaded == 6);
    CHECK(g_seams == "<>ss<><><><><>E.");
    // Each stage loads once.
    ext::LoadStartup();
    ext::LoadEngine();
    CHECK(g_seams == "<>ss<><><><><>E." && g_extensionsLoaded == 6);

    // The other architecture is refused before LoadLibrary, both architectures named; so is a manifest that
    // names none when this host is not x86.
    CHECK(Logged("extensions: 'other-arch' refused: wxl.json says an " + other + " DLL (extension.arch); this core is " +
                 mine + " and loads " + mine + " extensions only"));
    CHECK(OwnerOf("other-arch") == owners::kCore);
    CHECK(!GetModuleHandleA("other-arch.dll"));
    if (mine != "x86")
    {
        CHECK(Logged("extensions: 'unnamed-arch' refused: wxl.json says an x86 DLL (extension.arch); this core is " + mine));
        CHECK(!GetModuleHandleA("unnamed-arch.dll"));
    }

    // The service example: published and used once every extension had loaded.
    CHECK(Logged("wxl-tally: total 5"));
    CHECK(ext::GetInterface("example.tally", 1) != nullptr);

    // The settings: declared through wxl.settings, read back through the store, changed, heard by the extension.
    CHECK(Logged("wxl-test-greets: greets 1 time(s), enabled true"));
    std::string value;
    CHECK(wxl::runtime::settings::Shared().Get("wxl-test-greets", "Times", value) == WXL_OK && value == "1");
    CHECK(wxl::runtime::settings::Shared().Set("wxl-test-greets", "Times", "4") == WXL_OK);
    CHECK(Logged("wxl-test-greets: Times is now 4, 4 time(s)"));

    // Events arrive: the first frame once, the map, and an answer to OnInput.
    ev::Subscribe(ev::Event::OnUpdate, &HostTick, nullptr);
    Tick(100);
    CHECK(Logged("wxl-events: first frame at 100 ms"));
    CHECK(Logged("early: tick 100"));
    CHECK(Logged("wxl-test-crashes: tick 1"));
    const ev::WorldEnterArgs entered{ 571 };
    ev::Emit<ev::Event::OnWorldEnter>(entered);
    CHECK(Logged("wxl-events: entered map 571"));
    bool handled = false;
    const ev::InputArgs f12{ 0x0100, 0x7B, 0, &handled }, f11{ 0x0100, 0x7A, 0, &handled };
    ev::Emit<ev::Event::OnInput>(f11);
    CHECK(!handled);
    ev::Emit<ev::Event::OnInput>(f12);
    CHECK(handled);

    // The second tick: one extension throws. It is disabled, the others and the host go on.
    CHECK(owners::Running(raises) && owners::Running(crashes));
    Tick(116);
    CHECK(!owners::Running(raises));
    CHECK(Logged("wxl-test-raises: OnUpdate threw: second tick"));
    CHECK(Logged("extensions: 'wxl-test-raises' is disabled: a C++ exception nothing caught"));
    CHECK(owners::Running(crashes) && Logged("wxl-test-crashes: tick 2") && g_hostTicks == 2);

    // The third: another writes through null. Disabled, with the whole address of the fault in the line.
    Tick(132);
    CHECK(!owners::Running(crashes));
    CHECK(Logged("extensions: 'wxl-test-crashes' is disabled: an access violation writing 0x00000000 at 0x"));
    CHECK(Logged("(wxl-test-crashes.dll+0x"));
    CHECK(Logged("taken back: 1 subscriptions"));
    CHECK(g_hostTicks == 3 && Logged("early: tick 132"));
    if (sizeof(void*) == 8)
    {
        // A module of a 64-bit process sits above 4 GiB: the address printed has more than eight digits.
        const std::string log = Log();
        const size_t at = log.find("an access violation writing 0x00000000 at 0x");
        const size_t digits = at == std::string::npos ? 0 : log.find(' ', at + 44) - (at + 44);
        const uintptr_t module = reinterpret_cast<uintptr_t>(GetModuleHandleA("wxl-test-crashes.dll"));
        CHECK(module > 0xFFFFFFFFull ? digits > 8 : digits == 8);
        std::printf("fault address printed with %zu digits, module at 0x%llX\n", digits, static_cast<unsigned long long>(module));
    }

    // And the rest still runs.
    Tick(148);
    CHECK(g_hostTicks == 4 && Logged("early: tick 148") && !Logged("wxl-test-crashes: tick 4"));
    CHECK(owners::Running(events) && owners::Running(tally) && owners::Running(greets));

    std::printf("%d failure(s)\n", g_failures);
    wxl::log::Close("wxl-host-test done");
    // Without this process's static destructors: the extensions stay loaded, as in a host that exits.
    ExitProcess(g_failures == 0 ? 0 : 1);
}
