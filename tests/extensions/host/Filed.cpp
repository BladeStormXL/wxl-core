// SPDX-License-Identifier: GPL-3.0-or-later
// Test extension without a hook or a client address: it hears the interface files and the script files of wxl.xml, over
// the C table, and does with each what the test says (Test_File, Test_Source). A copy whose name ends with "-idle" hears none.

#include "wxl/Xml.hpp"
#include "wxl/wxl.hpp"

#include <cstring>

namespace
{
    const WXL_XmlApi* g_xml = nullptr;

    void __cdecl OnFile(WXL_XmlFile* file);
    void __cdecl OnSource(WXL_XmlSource* source);
}

extern "C" WXL_EXPORT const WXL_XmlApi* Test_Xml(void) { return g_xml; }
extern "C" WXL_EXPORT WXL_XmlFileFn     Test_File   = nullptr;
extern "C" WXL_EXPORT WXL_XmlSourceFn   Test_Source = nullptr;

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
    }
};

wxl::Export<Filed> extension;
