// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/xml/Files.hpp"

#include "common/Log.hpp"
#include "runtime/Owners.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/xml/Xml.hpp"

#include <cstring>
#include <deque>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <vector>

namespace wxl::runtime::xml::files
{
    /// One file being told.
    struct File
    {
        WXL_XmlFile               head{};
        void*                     root  = nullptr;
        bool                      known = false; ///< `nodes` was filled
        std::unordered_set<void*> nodes;         ///< the elements in the tree
        std::unordered_set<void*> gone;          ///< those taken out, with all under them
        std::vector<void*>        taken;         ///< the outermost one of each that was taken out
    };

    /// One script being told.
    struct Source
    {
        WXL_XmlSource head{};
        std::string*  other = nullptr; ///< the text given in place of the file's
        bool          given = false;
    };

    namespace
    {
        template <class Fn>
        struct Hearer
        {
            owners::Id owner;
            Fn         fn;
            void*      user;
            bool       dead = false; ///< its extension was disabled
        };
        /// In the order they were given; never moved nor removed while the session lasts.
        template <class Fn>
        struct Hearers
        {
            std::deque<Hearer<Fn>> list;
            uint32_t               alive = 0;
        };

        const Host*              g_host       = nullptr;
        bool                     g_registered = false;
        Hearers<WXL_XmlFileFn>   g_files;
        Hearers<WXL_XmlSourceFn> g_sources;
        struct Entered
        {
            const Standing* at;
            uint64_t        number;
            Told            told;
        };
        std::vector<Entered>     g_calls;      ///< the innermost last
        uint64_t                 g_number = 0; ///< the last one given to a Standing

        bool Serving() { return g_host && iface::IsMainThread(); }

        template <class Fn>
        int Hear(Hearers<Fn>& hearers, bool (*listen)(bool), Fn fn, void* user)
        {
            if (!g_host || !listen || !g_host->Aside) return WXL_E_UNSUPPORTED;
            const owners::Id owner = owners::Current();
            if (!Serving() || !owners::Running(owner)) return WXL_E_DENIED;
            if (!fn) return WXL_E_INVALID_ARGUMENT;
            if (!hearers.alive && !listen(true)) return WXL_E_UNSUPPORTED;
            hearers.list.push_back(Hearer<Fn>{ owner, fn, user });
            ++hearers.alive;
            return WXL_OK;
        }

        template <class Fn>
        uint32_t Mute(Hearers<Fn>& hearers, bool (*listen)(bool), owners::Id owner)
        {
            uint32_t muted = 0;
            for (Hearer<Fn>& one : hearers.list)
                if (one.owner == owner && !one.dead)
                {
                    one.dead = true;
                    ++muted;
                }
            hearers.alive -= muted;
            if (muted && !hearers.alive && listen) listen(false);
            return muted;
        }
        uint32_t MuteFiles(owners::Id owner) { return Mute(g_files, g_host ? g_host->ListenFiles : nullptr, owner); }
        uint32_t MuteSources(owners::Id owner) { return Mute(g_sources, g_host ? g_host->ListenSources : nullptr, owner); }

        /// One function called for one file. It holds no object with a destructor: a script error jumps over it.
        template <class Fn, class Head>
        struct Calling
        {
            const Hearer<Fn>* hearer;
            Head*             head;
            const char*       what;
        };

        /// Calls the function, as the client's own code and as its extension's. A script error it raised ends it alone.
        template <class Fn, class Head>
        void Call(const Hearer<Fn>& hearer, Head* head, const char* what, Told told)
        {
            using This = Calling<Fn, Head>;
            This             calling{ &hearer, head, what };
            const owners::Id before = owners::Current();
            const Standing   standing(told);
            char             error[256];
            const bool       returned = g_host->Aside(
                [](void* context) {
                    const auto* c = static_cast<const This*>(context);
                    owners::Call(
                        c->hearer->owner, c->what,
                        [](void* inner) {
                            const auto* one = static_cast<const This*>(inner);
                            one->hearer->fn(one->head);
                        },
                        context);
                },
                &calling, error, sizeof error);
            if (returned) return;
            owners::Resume(before);
            WLOG_WARN("xml: the function '%s' has for %s '%s' was stopped by a script error: %s", owners::Name(hearer.owner),
                      std::is_same_v<Fn, WXL_XmlFileFn> ? "the interface file" : "the script file", head->file, error);
        }

        // ---- the elements of a file ---------------------------------------------------------------------------------

        void* Raw(WXL_XmlNode node) { return const_cast<void*>(static_cast<const void*>(node)); }

        /// Every element from `top` down, `top` included, without its next ones.
        template <class Each>
        void Walk(void* top, Each each)
        {
            std::vector<void*> waiting{ top };
            while (!waiting.empty())
            {
                void* const node = waiting.back();
                waiting.pop_back();
                each(node);
                for (void* child = g_host->NodeFirstChild(node); child; child = g_host->NodeNext(child)) waiting.push_back(child);
            }
        }

        void Know(File& file)
        {
            if (file.known) return;
            file.known = true;
            Walk(file.root, [&](void* node) { file.nodes.insert(node); });
        }

        /// The file whose tree may be changed now, when the element is in it.
        File* FileOf(void* node)
        {
            File* const file = Serving() && node ? Now().file : nullptr;
            if (!file) return nullptr;
            Know(*file);
            return file->nodes.count(node) ? file : nullptr;
        }

        bool Place(void* parent, void* before)
        {
            File* const file = FileOf(parent);
            return file && (!before || (file->nodes.count(before) && g_host->NodeParent(before) == parent));
        }
    }

    void Bind(const Host* host)
    {
        g_host = host;
        if (host && !g_registered)
        {
            g_registered = true;
            owners::OnDisable("functions that hear the interface files", &MuteFiles);
            owners::OnDisable("functions that hear the script files", &MuteSources);
        }
        // Declared under a host that went away: the new one tells them too.
        if (host && g_files.alive && host->ListenFiles) host->ListenFiles(true);
        if (host && g_sources.alive && host->ListenSources) host->ListenSources(true);
    }

    bool NobodyHearsFiles() { return !g_files.alive; }
    bool NobodyHearsSources() { return !g_sources.alive; }

    void Parsed(const char* name, void* root)
    {
        if (!g_files.alive || !Serving() || !root) return;
        // The client's own text may go while a function has other files loaded.
        const std::string held = name ? name : "";
        File              file;
        file.root = root;
        // One given while the file is told hears the next file.
        const size_t count = g_files.list.size();
        for (size_t i = 0; i < count && g_host; ++i)
        {
            const Hearer<WXL_XmlFileFn>& one = g_files.list[i];
            if (one.dead || !owners::Running(one.owner)) continue;
            file.head            = {};
            file.head.structSize = sizeof(WXL_XmlFile);
            file.head.file       = held.c_str();
            file.head.root       = static_cast<WXL_XmlNode>(root);
            file.head.user       = one.user;
            Call(one, &file.head, "WXL_XmlFileFn", Told{ &file, nullptr });
        }
        if (g_host && g_host->NodeFree)
            for (void* const node : file.taken) g_host->NodeFree(node);
    }

    bool Read(const char* name, const char* text, uint32_t size, std::string* other)
    {
        if (!g_sources.alive || !Serving() || !name || UnderWtf(name)) return false;
        const std::string held = name;
        Source            source;
        source.other       = other;
        const size_t count = g_sources.list.size();
        for (size_t i = 0; i < count && g_host; ++i)
        {
            const Hearer<WXL_XmlSourceFn>& one = g_sources.list[i];
            if (one.dead || !owners::Running(one.owner)) continue;
            source.head            = {};
            source.head.structSize = sizeof(WXL_XmlSource);
            source.head.size       = source.given ? static_cast<uint32_t>(other->size()) : text ? size : 0;
            source.head.file       = held.c_str();
            source.head.text       = source.given ? other->c_str() : text ? text : "";
            source.head.user       = one.user;
            Call(one, &source.head, "WXL_XmlSourceFn", Told{ nullptr, &source });
        }
        return source.given;
    }

    bool UnderWtf(const char* file)
    {
        // The folders the name goes through, read as Windows does: either slash, "." and "..", and no dot or space at the end
        // of a folder's name.
        std::vector<std::string_view> folders;
        const std::string_view        name(file ? file : "");
        // A name that does not stay under the game's folder may come back to it by any way: each folder counts.
        bool leaves = !name.empty() && (name[0] == '/' || name[0] == '\\');
        bool met    = false;
        const auto isWtf = [](std::string_view folder) {
            return folder.size() == 3 && (folder[0] | 0x20) == 'w' && (folder[1] | 0x20) == 't' && (folder[2] | 0x20) == 'f';
        };
        const auto trimmed = [](std::string_view folder) {
            while (!folder.empty() && (folder.back() == '.' || folder.back() == ' ')) folder.remove_suffix(1);
            return folder;
        };
        for (size_t at = 0; at < name.size();)
        {
            const size_t end = name.find_first_of("/\\", at);
            if (end == std::string_view::npos) break; // the file itself
            std::string_view folder = name.substr(at, end - at);
            at                      = end + 1;
            if (folder.empty() || folder == ".") continue;
            if (folder == "..")
            {
                if (folders.empty()) leaves = true;
                else folders.pop_back();
                continue;
            }
            // A drive before the colon, or the name of a stream after it.
            if (const size_t colon = folder.find(':'); colon != std::string_view::npos)
            {
                leaves = true;
                met    = met || isWtf(trimmed(folder.substr(0, colon))) || isWtf(trimmed(folder.substr(colon + 1)));
            }
            folder = trimmed(folder);
            // Nothing but dots and spaces: where it leads is not worth telling.
            if (folder.empty()) leaves = true;
            met = met || isWtf(folder);
            folders.push_back(folder);
        }
        if (leaves) return met;
        return !folders.empty() && isWtf(folders.front());
    }

    Standing::Standing(Told told) : m_number(++g_number) { g_calls.push_back(Entered{ this, m_number, told }); }
    Standing::~Standing()
    {
        while (!g_calls.empty() && g_calls.back().number >= m_number) g_calls.pop_back();
        m_number = 0;
    }

    WXL_NOINLINE Told Now()
    {
        // The stack grows down: what stands lies above this, and holds the number it wrote.
        const char here = 0;
        while (!g_calls.empty())
        {
            const Entered& last = g_calls.back();
            if (static_cast<const void*>(last.at) > static_cast<const void*>(&here) && last.at->m_number == last.number) return last.told;
            g_calls.pop_back();
        }
        return {};
    }
    bool CanRead(void* node)
    {
        if (FileOf(node)) return true;
        const File* const file = Now().file;
        return file && file->gone.count(node);
    }
    bool TakenOut(void* node)
    {
        const File* const file = Now().file;
        if (!file) return false;
        for (void* const taken : file->taken)
            if (taken == node) return true;
        return false;
    }

    int __cdecl OnFile(WXL_XmlFileFn fn, void* user) { return Hear(g_files, g_host ? g_host->ListenFiles : nullptr, fn, user); }
    int __cdecl OnSource(WXL_XmlSourceFn fn, void* user)
    {
        return Hear(g_sources, g_host ? g_host->ListenSources : nullptr, fn, user);
    }

    int __cdecl NodeSetName(WXL_XmlNode node, const char* name)
    {
        return name && *name && FileOf(Raw(node)) && g_host->NodeSetName(Raw(node), name) ? 1 : 0;
    }
    int __cdecl NodeSetText(WXL_XmlNode node, const char* text)
    {
        return FileOf(Raw(node)) && g_host->NodeSetText(Raw(node), text ? text : "") ? 1 : 0;
    }
    int __cdecl NodeSetAttribute(WXL_XmlNode node, const char* name, const char* value)
    {
        return name && *name && FileOf(Raw(node)) && g_host->NodeSetAttribute(Raw(node), name, value) ? 1 : 0;
    }
    WXL_XmlNode __cdecl NodeAdd(WXL_XmlNode parent, WXL_XmlNode before, const char* name)
    {
        if (!name || !*name || !Place(Raw(parent), Raw(before))) return nullptr;
        void* const made = g_host->NodeAdd(Raw(parent), Raw(before), name);
        if (made) Now().file->nodes.insert(made);
        return static_cast<WXL_XmlNode>(made);
    }
    WXL_XmlNode __cdecl NodeCopy(WXL_XmlNode node, WXL_XmlNode parent, WXL_XmlNode before)
    {
        if (!FileOf(Raw(node)) || !Place(Raw(parent), Raw(before))) return nullptr;
        void* const made = g_host->NodeCopy(Raw(node), Raw(parent), Raw(before));
        if (made) Walk(made, [file = Now().file](void* one) { file->nodes.insert(one); });
        return static_cast<WXL_XmlNode>(made);
    }
    int __cdecl NodeMove(WXL_XmlNode node, WXL_XmlNode parent, WXL_XmlNode before)
    {
        const File* const file = FileOf(Raw(node));
        if (!file || Raw(node) == file->root || !Place(Raw(parent), Raw(before))) return 0;
        for (void* up = Raw(parent); up; up = g_host->NodeParent(up))
            if (up == Raw(node)) return 0;
        // In front of itself: it is there.
        if (node == before) return 1;
        return g_host->NodeMove(Raw(node), Raw(parent), Raw(before)) ? 1 : 0;
    }
    int __cdecl NodeRemove(WXL_XmlNode node)
    {
        File* const file = FileOf(Raw(node));
        if (!file || Raw(node) == file->root || !g_host->NodeRemove(Raw(node))) return 0;
        Walk(Raw(node), [file](void* one) {
            file->nodes.erase(one);
            file->gone.insert(one);
        });
        file->taken.push_back(Raw(node));
        return 1;
    }

    int __cdecl SourceSetText(WXL_XmlSource* source, const char* text, uint32_t size)
    {
        Source* const told = Now().source;
        if (!Serving() || !told || source != &told->head || !text) return 0;
        // It may be a part of the text given before.
        std::string copy(text, size);
        told->other->swap(copy);
        told->given     = true;
        told->head.text = told->other->c_str();
        told->head.size = size;
        return 1;
    }

    void Forget()
    {
        g_host    = nullptr;
        g_files   = {};
        g_sources = {};
        g_calls.clear();
    }
}
