// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: it hears the interface files and the script files of wxl.xml, over
// the C table, and does with each what the test says (Test_File, Test_Source). Its word is the attribute of a frame that has
// its own name (Test_Word). A copy whose name ends with "-idle" hears none.

#include "wxl/Xml.hpp"
#include "wxl/wxl.hpp"

#include <cstring>

namespace
{
    const WXL_XmlApi* g_xml = nullptr;

    void __cdecl OnFile(WXL_XmlFile* file);
    void __cdecl OnSource(WXL_XmlSource* source);
    int __cdecl  OnWord(WXL_XmlCall* call);
}

extern "C" WXL_EXPORT const WXL_XmlApi* Test_Xml(void) { return g_xml; }
extern "C" WXL_EXPORT WXL_XmlFileFn     Test_File   = nullptr;
extern "C" WXL_EXPORT WXL_XmlSourceFn   Test_Source = nullptr;
extern "C" WXL_EXPORT void (*Test_Word)(WXL_XmlCall* call) = nullptr;

namespace
{
    void __cdecl OnFile(WXL_XmlFile* file)
    {
        if (Test_File) Test_File(file);
    }
    void __cdecl OnSource(WXL_XmlSource* source)
    {
        if (Test_Source) Test_Source(source);
    }
    int __cdecl OnWord(WXL_XmlCall* call)
    {
        if (Test_Word) Test_Word(call);
        return WXL_XML_HANDLED;
    }
}

class Filed : public wxl::Extension
{
    void OnStart() override
    {
        g_xml = static_cast<const WXL_XmlApi*>(wxl::Api()->GetInterface(WXL_XML_API_NAME, WXL_XML_API_VERSION));
        if (!g_xml || std::strstr(Name(), "-idle")) return;
        if (g_xml->OnFile(nullptr, nullptr) != WXL_E_INVALID_ARGUMENT || g_xml->OnSource(nullptr, nullptr) != WXL_E_INVALID_ARGUMENT ||
            g_xml->OnFile(&OnFile, &Test_File) != WXL_OK || g_xml->OnSource(&OnSource, &Test_Source) != WXL_OK)
            wxl::Log::Warn("wrong: the files are not heard");
        WXL_XmlWord word{};
        word.structSize = sizeof word;
        word.kind       = WXL_XML_ATTRIBUTE;
        word.type       = "Frame";
        word.name       = Name();
        word.when       = WXL_XML_AFTER;
        word.fn         = &OnWord;
        if (g_xml->Declare(&word) != WXL_OK) wxl::Log::Warn("wrong: the word is not declared");
    }
};

wxl::Export<Filed> extension;
