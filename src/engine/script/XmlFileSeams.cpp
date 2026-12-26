// SPDX-License-Identifier: GPL-3.0-or-later
// The files of wxl.xml over the 32-bit client's loader.
//
// An interface file. FrameXML_ProcessFile (0x00813EE0) takes each line of a table of contents and each file an interface
// file names. One whose extension is .lua goes to FrameScript_ExecuteFile (0x00813FD5); any other is read and parsed by
// FrameXML_LoadXML (0x00812530, called at 0x00813FEC), which answers the tree or null, and what ProcessFile does next is
// load it. So a file is told as FrameXML_LoadXML returns. The key bindings are read by the same function from elsewhere
// (0x0084D27A) and are not told: only a call ProcessFile was about to make is.
//
// A script file. FrameScript_ExecuteFile (0x00818F60) reads it, adds its bytes to the checksum, then calls
// FrameScript_ExecuteBuffer (0x00818E50, at 0x008190A4, its only call in the client) with the bytes, "@" and the name of the
// file, and the table of the addon, a value on the script stack the function finds by its place. The file is told as
// ExecuteBuffer is entered, before every other handler: what they put around a text goes around the text given here.
// The checksum is that of the file as read. An extension that calls ExecuteBuffer for a text of its own is not told.
//
// The tree. Each {root, current} pair XMLTree_Load (0x00814D90) answers holds nodes of 0x38 bytes: an object the client
// ties to it +0x00, parent +0x04, first child +0x08, name +0x0C (an RCString, its text at +0x14), text +0x18, a block of the
// client's allocator, and its length +0x1C, attributes +0x20 (an array of 0x18 bytes each: the name, an RCString, then the
// value, one more), the place in the parent's text +0x30, next sibling +0x34. A node comes from a list of free ones or from the
// client's pool, both reached by the parser's own begin_element (0x00814B50), and goes back to the list with all under and
// after it (XMLNode::Recycle 0x00814CE0), as XMLTree_Free does (0x00814D60). So one made here is made and freed as any other. An
// RCString is a text the client keeps once for all (RCString::Copy 0x0047CF80): setting another frees nothing.
// XMLNode::Detach (0x00814650) takes a node out of its parent and clears its parent and its next.

#include "engine/script/XmlFileSeams.hpp"

#include "common/Log.hpp"
#include "engine/hook/Hook.hpp"
#include "runtime/Owners.hpp"
#include "runtime/xml/Files.hpp"
#include "wxl/game/Binding.hpp"
#include "wxl/offsets/RCString.hpp"
#include "wxl/offsets/TSGrowableArray.hpp"
#include "wxl/offsets/XMLNode.hpp"
#include "wxl/offsets/free/B.hpp"
#include "wxl/offsets/free/F.hpp"
#include "wxl/offsets/free/FrameScript.hpp"
#include "wxl/offsets/free/S.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    namespace off    = wxl::offsets;
    namespace owners = wxl::runtime::owners;
    namespace files  = wxl::runtime::xml::files;
    using wxl::game::Native;
    using wxl::game::Read;
    using wxl::game::Write;

    constexpr uintptr_t kParent = 0x04, kChild = 0x08, kName = 0x0C, kText = 0x18, kLength = 0x1C, kAttributes = 0x20, kPlace = 0x30,
                        kNext = 0x34;
    constexpr uintptr_t kStringText = 0x08; // in an RCString
    constexpr uintptr_t kArrayCount = 0x04, kArrayData = 0x08;
    constexpr uintptr_t kAttributeSize = 0x18, kAttributeValue = 0x0C;
    static_assert(off::XMLNode::Detach == 0x00814650 && off::XMLNode::SetAttribute == 0x00814C40 && off::XMLNode::Recycle == 0x00814CE0 &&
                  off::RCString::Copy_47CF80 == 0x0047CF80 && off::begin_element == 0x00814B50 && off::SMemAlloc == 0x0076E540 &&
                  off::SMemFree == 0x0076E5A0 && off::FrameXML_ProcessFile == 0x00813EE0 && off::FrameXML_LoadXML == 0x00812530 &&
                  off::FrameScript_ExecuteFile == 0x00818F60 && off::FrameScript_ExecuteBuffer == 0x00818E50);
    constexpr uintptr_t kSetCount = off::TSGrowableArray_CXMLAttribute::SetCount; // it grows and shrinks the array
    static_assert(kSetCount == 0x008149E0);

    using StringCopyFn   = void*(__thiscall*)(void* string, const char* text);
    using NodeFn         = void(__thiscall*)(void* node);
    using SetAttributeFn = void(__thiscall*)(void* node, const char* name, const char* value);
    using SetCountFn     = void(__thiscall*)(void* array, uint32_t count);
    using BeginFn        = void(__cdecl*)(void* tree, const char* name, const char** attributes);
    using AllocFn        = off::SMemAllocFn;
    using FreeFn         = off::SMemFreeFn;

    uintptr_t Address(void* node) { return reinterpret_cast<uintptr_t>(node); }
    void*     Part(void* node, uintptr_t offset) { return reinterpret_cast<void*>(Address(node) + offset); }
    template <class T>
    T At(void* node, uintptr_t offset) { return Read<T>(Address(node) + offset); }

    void SetString(void* string, const char* text) { Native<StringCopyFn>(off::RCString::Copy_47CF80)(string, text); }

    void SetText(void* node, const char* text, size_t size)
    {
        if (void* const old = At<void*>(node, kText)) Native<FreeFn>(off::SMemFree)(old, "XMLNode", 0, 0);
        char* block = nullptr;
        if (size)
        {
            block = static_cast<char*>(Native<AllocFn>(off::SMemAlloc)(size + 1, "XMLNode", 0, 0));
            std::memcpy(block, text, size);
            block[size] = 0;
        }
        Write<char*>(Address(node) + kText, block);
        Write<uint32_t>(Address(node) + kLength, static_cast<uint32_t>(size));
    }

    /// A node of the client's, in no tree. `attributes` ends with a null name.
    void* Make(const char* name, const char** attributes)
    {
        void* tree[2] = { nullptr, nullptr }; // no root and no element open: the node made is the root
        Native<BeginFn>(off::begin_element)(tree, name, attributes);
        return tree[0];
    }

    /// Among the children of `parent`, in front of `before`, last for null.
    void Insert(void* node, void* parent, void* before)
    {
        uintptr_t slot = Address(parent) + kChild;
        while (Read<void*>(slot) != before) slot = Address(Read<void*>(slot)) + kNext;
        Write<void*>(slot, node);
        Write<void*>(Address(node) + kNext, before);
        Write<void*>(Address(node) + kParent, parent);
        Write<uint32_t>(Address(node) + kPlace, At<void*>(parent, kText) ? At<uint32_t>(parent, kLength) : 0);
    }

    void* Clone(void* node)
    {
        std::vector<const char*> attributes;
        const auto               count = At<uint32_t>(node, kAttributes + kArrayCount);
        const auto               data  = At<uintptr_t>(node, kAttributes + kArrayData);
        for (uint32_t i = 0; i < count; ++i)
            if (const char* const name = Read<const char*>(data + i * kAttributeSize + kStringText))
            {
                attributes.push_back(name);
                attributes.push_back(Read<const char*>(data + i * kAttributeSize + kAttributeValue + kStringText));
            }
        attributes.push_back(nullptr);
        attributes.push_back(nullptr);
        void* const made = Make(At<const char*>(node, kName + kStringText), attributes.data());
        if (const char* const text = At<const char*>(node, kText)) SetText(made, text, At<uint32_t>(node, kLength));
        uintptr_t slot = Address(made) + kChild;
        for (void* child = At<void*>(node, kChild); child; child = At<void*>(child, kNext))
        {
            void* const copy = Clone(child);
            Write<void*>(Address(copy) + kParent, made);
            Write<uint32_t>(Address(copy) + kPlace, At<uint32_t>(child, kPlace));
            Write<void*>(slot, copy);
            slot = Address(copy) + kNext;
        }
        return made;
    }

    // ---- the files --------------------------------------------------------------------------------------------------

    using ProcessFn = void(__cdecl*)(const char* file, void* wrapper, void* checksum, void* status);
    using LoadFn    = void*(__cdecl*)(const char* file, void* checksum, void* status);
    using FileFn    = int(__cdecl*)(const char* file, void* wrapper, void* checksum, void* status);
    using BufferFn  = int(__cdecl*)(const char* text, size_t size, const char* name, void* status, void* wrapper);

    ProcessFn g_origProcess = nullptr;
    LoadFn    g_origLoad    = nullptr;
    FileFn    g_origFile    = nullptr;
    BufferFn  g_origBuffer  = nullptr;

    /// Stands on the stack around a function of the client that is about to make one call: Take, from the detour of that
    /// call, answers whether it is that one, once. A script error or a fault that jumps over it leaves nothing behind: one
    /// that stands no more is told by its place on the stack and the number written there.
    template <class Tag>
    class Expected
    {
    public:
        Expected() : m_number(++s_last), m_outer(s_now) { s_now = Standing{ this, m_number }; }
        ~Expected()
        {
            m_number = 0;
            s_now    = m_outer;
        }
        Expected(const Expected&)            = delete;
        Expected& operator=(const Expected&) = delete;

        /// `below`: something in the frame of the caller.
        static bool Take(const void* below)
        {
            const Standing now = s_now;
            s_now              = Standing{};
            // The stack grows down: what stands lies above.
            return now.at && static_cast<const void*>(now.at) > below && now.at->m_number == now.number;
        }

    private:
        struct Standing
        {
            const Expected* at     = nullptr;
            uint32_t        number = 0;
        };
        volatile uint32_t      m_number;
        const Standing         m_outer;
        inline static Standing s_now;
        inline static uint32_t s_last = 0;
    };
    struct Parse;
    struct Compile;

    /// As FrameXML_ProcessFile tells the two (0x00813FA5): what is after the last dot.
    bool IsScript(const char* file)
    {
        const char* const dot = file ? std::strrchr(file, '.') : nullptr;
        return dot && _stricmp(dot, ".lua") == 0;
    }

    void __cdecl ProcessDetour(const char* file, void* wrapper, void* checksum, void* status)
    {
        if (files::NobodyHearsFiles() || IsScript(file))
        {
            g_origProcess(file, wrapper, checksum, status);
            return;
        }
        const Expected<Parse> expected;
        g_origProcess(file, wrapper, checksum, status);
    }

    void* __cdecl LoadDetour(const char* file, void* checksum, void* status)
    {
        const char  here = 0;
        const bool  told = Expected<Parse>::Take(&here);
        void* const tree = g_origLoad(file, checksum, status);
        if (told && tree) files::Parsed(file, *static_cast<void**>(tree));
        return tree;
    }

    int __cdecl FileDetour(const char* file, void* wrapper, void* checksum, void* status)
    {
        if (files::NobodyHearsSources()) return g_origFile(file, wrapper, checksum, status);
        const Expected<Compile> expected;
        return g_origFile(file, wrapper, checksum, status);
    }

    /// The text to compile in place of the file's, in a block of the client's; null for the file's own. The frame around the
    /// client's function then holds nothing with a destructor.
    char* Given(const char* text, size_t size, const char* name, size_t* otherSize)
    {
        std::string other;
        if (!files::Read(name + 1, text, static_cast<uint32_t>(size), &other)) return nullptr;
        char* const block = static_cast<char*>(Native<AllocFn>(off::SMemAlloc)(other.size() + 1, "XMLNode", 0, 0));
        std::memcpy(block, other.c_str(), other.size() + 1);
        *otherSize = other.size();
        return block;
    }

    int __cdecl BufferDetour(const char* text, size_t size, const char* name, void* status, void* wrapper)
    {
        const char here = 0;
        if (!Expected<Compile>::Take(&here) || !text || !name || *name != '@') return g_origBuffer(text, size, name, status, wrapper);
        size_t      otherSize = 0;
        char* const other     = Given(text, size, name, &otherSize);
        if (!other) return g_origBuffer(text, size, name, status, wrapper);
        const int ran = g_origBuffer(other, otherSize, name, status, wrapper);
        Native<FreeFn>(off::SMemFree)(other, "XMLNode", 0, 0);
        return ran;
    }

    /// Before every handler of an extension, so that the text given is what they are given; after them, so that they
    /// see the tree the functions of OnFile left.
    constexpr int kFirst = -1000, kLast = 1000;

    template <class Detour, class Original>
    bool Hook(const char* name, uintptr_t address, Detour detour, Original* original, int priority)
    {
        return wxl::hook::Install(name, address, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original), priority);
    }

    enum class Hooked
    {
        No,
        Attached, ///< not enabled yet
        Yes,
        Refused,
    };

    /// Attached once. The enable is every hook's of the process: one that fails may be for a hook of anybody, so the next
    /// call tries it again. The hooks are the core's own: the extension whose call this is may be disabled, and the others still hear.
    template <class Install>
    bool Attach(Hooked& hooked, const char* what, Install install)
    {
        if (hooked == Hooked::No || hooked == Hooked::Attached)
        {
            const owners::Id caller = owners::Current();
            owners::Resume(owners::kCore);
            if (hooked == Hooked::No) hooked = install() ? Hooked::Attached : Hooked::Refused;
            if (hooked == Hooked::Attached && wxl::hook::EnableAll()) hooked = Hooked::Yes;
            owners::Resume(caller);
            if (hooked == Hooked::Refused) WLOG_WARN("xml: the loader of the %s could not be hooked: they are not told", what);
            if (hooked == Hooked::Attached)
                WLOG_WARN("xml: the hooks of the loader of the %s could not be enabled: tried again at the next call that asks for it", what);
        }
        return hooked == Hooked::Yes;
    }
}

namespace wxl::script::xmlfiles
{
    int NodeSetName(void* node, const char* name)
    {
        SetString(Part(node, kName), name);
        return 1;
    }

    int NodeSetText(void* node, const char* text)
    {
        // It may be the element's own: read before the old block goes.
        const std::string copy = text;
        SetText(node, copy.data(), copy.size());
        return 1;
    }

    int NodeSetAttribute(void* node, const char* name, const char* value)
    {
        if (value)
        {
            Native<SetAttributeFn>(off::XMLNode::SetAttribute)(node, name, value);
            return 1;
        }
        // The name may be that of the attribute itself, which the client keeps: nothing below frees a text.
        void* const array = Part(node, kAttributes);
        auto        count = At<uint32_t>(array, kArrayCount);
        const auto  data  = At<uintptr_t>(array, kArrayData);
        for (uint32_t i = 0; i < count;)
        {
            const char* const own = Read<const char*>(data + i * kAttributeSize + kStringText);
            if (!own || _stricmp(own, name) != 0)
            {
                ++i;
                continue;
            }
            for (uint32_t at = i; at + 1 < count; ++at)
                for (const uintptr_t part : { uintptr_t{ 0 }, kAttributeValue })
                    SetString(reinterpret_cast<void*>(data + at * kAttributeSize + part),
                              Read<const char*>(data + (at + 1) * kAttributeSize + part + kStringText));
            Native<SetCountFn>(kSetCount)(array, --count);
        }
        return 1;
    }

    void* NodeAdd(void* parent, void* before, const char* name)
    {
        const char* none[2] = { nullptr, nullptr };
        void* const made    = Make(name, none);
        if (made) Insert(made, parent, before);
        return made;
    }

    void* NodeCopy(void* node, void* parent, void* before)
    {
        // Whole before it takes its place: it may go under the element it is a copy of.
        void* const made = Clone(node);
        if (made) Insert(made, parent, before);
        return made;
    }

    int NodeMove(void* node, void* parent, void* before)
    {
        Native<NodeFn>(off::XMLNode::Detach)(node);
        Insert(node, parent, before);
        return 1;
    }

    int NodeRemove(void* node)
    {
        Native<NodeFn>(off::XMLNode::Detach)(node);
        return 1;
    }

    void NodeFree(void* node) { Native<NodeFn>(off::XMLNode::Recycle)(node); }

    bool ListenFiles(bool heard)
    {
        static Hooked hooked = Hooked::No;
        if (!heard) return true;
        return Attach(hooked, "interface files", [] {
            return Hook("FrameXML_ProcessFile", off::FrameXML_ProcessFile, &ProcessDetour, &g_origProcess, kLast) &&
                   Hook("FrameXML_LoadXML", off::FrameXML_LoadXML, &LoadDetour, &g_origLoad, kLast);
        });
    }

    bool ListenSources(bool heard)
    {
        static Hooked hooked = Hooked::No;
        if (!heard) return true;
        return Attach(hooked, "script files", [] {
            return Hook("FrameScript_ExecuteFile", off::FrameScript_ExecuteFile, &FileDetour, &g_origFile, kLast) &&
                   Hook("FrameScript_ExecuteBuffer", off::FrameScript_ExecuteBuffer, &BufferDetour, &g_origBuffer, kFirst);
        });
    }
}
