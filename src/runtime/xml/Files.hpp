// SPDX-License-Identifier: GPL-3.0-or-later
// The files of the wxl.xml service: who hears each interface file once it is parsed and may change its tree, and who hears
// each script file once it is read and may give another text. The host tells the files and changes the client's tree; what
// is asked of it is checked here first, so both clients refuse the same things.
//
// An element is good in one call: the innermost one that runs, for its own file. The elements of the file are listed at the
// first one an extension names, and no other pointer is read. An element that was taken out stays readable until every
// function was called for the file, and is given back to the host then.

#pragma once

#include "wxl/abi/Xml.h"

#include <cstdint>
#include <string>

namespace wxl::runtime::xml
{
    struct Host;
}

namespace wxl::runtime::xml::files
{
    /// The host of Bind, null for none.
    void Bind(const Host* host);

    // ---- what the host tells, on the main thread --------------------------------------------------------------------
    /// No function hears the files, the scripts: the host may tell nothing.
    bool NobodyHearsFiles();
    bool NobodyHearsSources();
    /// `root` is the outermost element of the file `file`, parsed and not loaded yet. The tree may be another one after it.
    void Parsed(const char* file, void* root);
    /// The script file `file` was read. True: `other` is the text to compile in its place. A file under the WTF folder is told
    /// to nobody.
    bool Read(const char* file, const char* text, uint32_t size, std::string* other);

    /// Whether the name leads under the folder WTF, however it is written.
    bool UnderWtf(const char* file);

    // ---- the call that runs -------------------------------------------------------------------------------------------
    /// What an extension may name while its function runs: a file's elements, or a script's text, or neither in a word.
    struct Told
    {
        struct File*   file   = nullptr;
        struct Source* source = nullptr;
    };
    /// Makes `told` the call that runs and answers the one before, to be put back after it.
    Told Enter(Told told);
    /// A file or a script is being told.
    bool Telling();
    /// Whether a function of OnFile runs, innermost: an element it names is asked with CanRead.
    bool TellingFile();
    /// Whether the function that runs may read the element.
    bool CanRead(void* node);
    /// Whether the element was taken out by itself: it has no parent and no next.
    bool TakenOut(void* node);

    // ---- the table -------------------------------------------------------------------------------------------------
    int __cdecl         OnFile(WXL_XmlFileFn fn, void* user);
    int __cdecl         NodeSetName(WXL_XmlNode node, const char* name);
    int __cdecl         NodeSetText(WXL_XmlNode node, const char* text);
    int __cdecl         NodeSetAttribute(WXL_XmlNode node, const char* name, const char* value);
    WXL_XmlNode __cdecl NodeAdd(WXL_XmlNode parent, WXL_XmlNode before, const char* name);
    WXL_XmlNode __cdecl NodeCopy(WXL_XmlNode node, WXL_XmlNode parent, WXL_XmlNode before);
    int __cdecl         NodeMove(WXL_XmlNode node, WXL_XmlNode parent, WXL_XmlNode before);
    int __cdecl         NodeRemove(WXL_XmlNode node);
    int __cdecl         OnSource(WXL_XmlSourceFn fn, void* user);
    int __cdecl         SourceSetText(WXL_XmlSource* source, const char* text, uint32_t size);

    /// Forgets everything, the host included: for a test.
    void Forget();
}
