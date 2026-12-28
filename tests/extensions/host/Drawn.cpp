// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension with hand-written entry points, for a host that serves wxl.drawing. Staged under several folder names, its
// name is its file's. The test gives it what to do (Test_As), and a script reaches it through the function "TD_<name>":
// (what, widget, number, flags) answers what the service answered; "fault" clips the widget, then faults.

#include "wxl/abi/Drawing.h"
#include "wxl/abi/Plugin.h"
#include "wxl/abi/Script.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace
{
    const WXL_Api*        g_api      = nullptr;
    const WXL_ScriptApi*  g_script   = nullptr;
    const WXL_DrawingApi* g_drawing  = nullptr;
    char                  g_name[64] = "drawn";
    uint32_t              g_self     = 0;
    int* volatile         g_absent   = nullptr;

    void ReadName()
    {
        HMODULE module = nullptr;
        char    path[MAX_PATH] = {};
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&ReadName), &module);
        GetModuleFileNameA(module, path, MAX_PATH);
        const char* file = std::strrchr(path, '\\');
        std::snprintf(g_name, sizeof g_name, "%s", file ? file + 1 : path);
        if (char* dot = std::strrchr(g_name, '.')) *dot = 0;
    }

    void __cdecl FromScript(WXL_ScriptCall* call)
    {
        const char*      what   = g_script->Text(call, 1, nullptr);
        const WXL_Widget widget = g_script->Widget(call, 2);
        const auto       number = static_cast<int32_t>(g_script->Number(call, 3));
        const auto       flags  = static_cast<uint32_t>(g_script->Number(call, 4));
        WXL_ScriptValue  answer{};
        answer.type = 3;
        if (!what) return;
        if (!std::strcmp(what, "clip")) answer.number = g_drawing->Clip(widget, flags);
        if (!std::strcmp(what, "level")) answer.number = g_drawing->Level(widget, number, flags);
        if (!std::strcmp(what, "sub-level")) answer.number = g_drawing->SubLevel(widget, number);
        // The number is a border in pixels, the turn thousandths of one.
        const WXL_DrawingPicture picture = { sizeof picture, flags, 0, 0, 1, 1, float(number), float(number), float(number), float(number), 1, 0 };
        if (!std::strcmp(what, "picture")) answer.number = g_drawing->Picture(widget, &picture);
        if (!std::strcmp(what, "no picture")) answer.number = g_drawing->Picture(widget, nullptr);
        if (!std::strcmp(what, "turn")) answer.number = g_drawing->Turn(widget, float(number) / 1000, 0.5f, 0.5f);
        // The number is the mask, the end of a sweep in thousandths of a turn, or nonzero for the stock state.
        const WXL_DrawingMask   mask   = { sizeof mask, flags, flags, 0, static_cast<WXL_Widget>(number) };
        const WXL_DrawingEffect effect = { sizeof effect, 0, 0, 0, 0, float(number) / 1000, 0, 0, 0, 0, 0, 0 };
        if (!std::strcmp(what, "masks")) answer.number = g_drawing->Masks(widget, &mask, 1);
        if (!std::strcmp(what, "effect")) answer.number = g_drawing->Effect(widget, &effect);
        if (!std::strcmp(what, "own")) answer.number = g_drawing->OwnDrawing(widget, number);
        // The number is the target, the flags the property.
        const WXL_DrawingAnimation change = { sizeof change, flags, static_cast<WXL_Widget>(number), {}, { 1, 1 }, 0.5f, 0.5f, 0, 0, 0, 0 };
        if (!std::strcmp(what, "animate")) answer.number = g_drawing->Animation(widget, &change);
        if (!std::strcmp(what, "no animation")) answer.number = g_drawing->Animation(widget, nullptr);
        if (!std::strcmp(what, "group end")) answer.number = g_drawing->GroupEnd(widget, flags);
        // The flags are the lines, the number of a scale thousandths.
        const WXL_DrawingText text = { sizeof text, flags, 1, -1, 0, 0 };
        if (!std::strcmp(what, "text")) answer.number = g_drawing->Text(widget, &text);
        if (!std::strcmp(what, "look")) answer.number = g_drawing->Look(widget, flags);
        if (!std::strcmp(what, "scale")) answer.number = g_drawing->Scale(widget, float(number) / 1000);
        if (!std::strcmp(what, "play")) answer.number = g_drawing->PlayFrom(widget, float(number) / 1000);
        // The number is how far the upper left corner goes to the right, 0 the stock state.
        const float corners[8] = { float(number) };
        if (!std::strcmp(what, "corners")) answer.number = g_drawing->Corners(widget, corners);
        if (!std::strcmp(what, "fault"))
        {
            g_drawing->Clip(widget, flags);
            *g_absent = 1;
        }
        g_script->Return(call, &answer, 1);
    }

    const WXL_PluginInfo g_info = { sizeof(WXL_PluginInfo), WXL_API_VERSION, g_name, 1,
                                    WXL_CLIENT_BUILD,       WXL_SDK_VERSION };
}

extern "C"
{
    /// Runs `fn` as this extension's code; what Run answered.
    WXL_EXPORT int Test_As(void (*fn)(void*), void* context) { return g_api->Run(g_self, fn, context); }
    /// The wxl.drawing found by this extension when it loaded.
    WXL_EXPORT const WXL_DrawingApi* Test_Drawing() { return g_drawing; }

    WXL_EXPORT const WXL_PluginInfo* __cdecl WXL_Query(void)
    {
        ReadName();
        return &g_info;
    }

    WXL_EXPORT int __cdecl WXL_Load(const WXL_Api* api)
    {
        g_api     = api;
        g_self    = api->Self();
        g_script  = static_cast<const WXL_ScriptApi*>(api->GetInterface(WXL_SCRIPT_API_NAME, WXL_SCRIPT_API_VERSION));
        g_drawing = static_cast<const WXL_DrawingApi*>(api->GetInterface(WXL_DRAWING_API_NAME, WXL_DRAWING_API_VERSION));
        api->Log(WXL_LOG_INFO, g_name, g_drawing ? "loaded: wxl.drawing found" : "loaded: no wxl.drawing");
        char name[96];
        std::snprintf(name, sizeof name, "TD_%s", g_name);
        return !g_drawing || (g_script && g_script->AddFunction(name, &FromScript) == WXL_OK) ? 1 : 0;
    }
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
