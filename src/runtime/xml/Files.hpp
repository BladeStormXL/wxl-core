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
    /// What an extension may name while its function runs: a file's elements, or a script's text, or, in a word, what its call
    /// was given. One of the three; none outside every call.
    struct Told
    {
        struct File*   file   = nullptr;
        struct Source* source = nullptr;
        void*          word   = nullptr; ///< the registry of the words' own record of the call
    };
    /// Stands on the stack around one call of an extension's function. A script error that jumps over it ends nothing: the
    /// one that stands no more is told by its place and by the number written there, and is dropped when the innermost is
    /// asked for, so what ran around it runs again and nothing names a frame that is gone.
    class Standing
    {
    public:
        explicit Standing(Told told);
        ~Standing();
        Standing(const Standing&)            = delete;
        Standing& operator=(const Standing&) = delete;

    private:
        friend Told Now();
        volatile uint64_t m_number;
    };
    /// What the innermost call that stands may name.
    Told Now();
    /// Whether the function that runs is one of OnFile and may read the element.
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
