// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/xml/Xml.hpp"

#include "common/Log.hpp"
#include "common/Standing.hpp"
#include "runtime/script/Interface.hpp"
#include "runtime/script/Script.hpp"
#include "runtime/xml/Files.hpp"

#include <algorithm>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wxl::runtime::xml
{
    namespace
    {
        struct Word
        {
            owners::Id               owner = owners::kCore;
            uint32_t                 kind  = 0;
            std::string              type, path, name;
            std::vector<std::string> steps; ///< the names of `path`
            uint32_t                 when  = 0;
            uint32_t                 flags = 0;
            std::vector<std::string> after;
            WXL_XmlWordFn            fn    = nullptr;
            void*                    user  = nullptr;
            uint32_t                 hash  = 0; ///< of `name`, without case
            uint32_t                 rank  = 0; ///< its place in a moment
            bool                     dead  = false; ///< its extension was disabled
        };

        /// The words of one class of objects, found once: its type's and those of the bases.
        struct TypeWords
        {
            uint32_t                                        version = 0;
            std::unordered_multimap<uint32_t, const Word*>  attributes; ///< of the element itself, by the hash of the name
            std::unordered_multimap<uint32_t, const Word*>  blocks;
            std::vector<const Word*>                        pathed;
            bool                                            any = false;
            bool                                            base = false; ///< one of them is at Base
        };

        struct Level
        {
            void*        object = nullptr;
            void*        node   = nullptr;
            const TypeWords* words  = nullptr;
            uint64_t     taint  = 0;
            bool         ofTemplate = false;
            bool         based = false; ///< its words at Base have run
            bool         closing = false; ///< its words at After run now
            bool         mute  = false; ///< the client gave no security for it: none of its words runs
            bool         extra = false; ///< a template a word asked for
            uint64_t     mark  = 0; ///< the number of the last Mark made when it began
        };

        /// One thing a level said for a word.
        struct Said
        {
            const Word* word  = nullptr;
            void*       level = nullptr;
            void*       node  = nullptr;
            const char* value = nullptr; ///< the node's own text: good while the level is read
        };

        /// An element kept past the call that lent it. The extension names it by its address with the lowest bit set,
        /// which no element of the client has.
        struct Copy
        {
            std::string                                      name, text;
            std::vector<std::pair<std::string, std::string>> attributes;
            const Copy *                                     parent = nullptr, *first = nullptr, *next = nullptr;
            const void*                                      from = nullptr; ///< the element it was made from: compared, never read
        };
        /// The element of one level with all that is under it, shared by the calls its words wait with.
        struct Tree
        {
            std::deque<Copy> nodes; ///< the level first; never moved: they point at each other
        };

        /// The same, kept for later: its own copy of the text, the security of the level.
        struct Kept
        {
            const Word* word   = nullptr;
            uint64_t    widget = 0;
            void*       level  = nullptr;
            void*       node   = nullptr;
            bool        hasValue = false;
            std::string value;
            uint64_t    taint = 0;
            std::shared_ptr<const Tree> tree; ///< what `level` and `node` name
            uint64_t    mark  = 0; ///< that of the level
        };

        /// The head is what the extension is given.
        struct Call
        {
            WXL_XmlCall head{};
            const Word* word  = nullptr;
            void*       object = nullptr; ///< at Base and After: the object of the level
            uint64_t    taint  = 0;       ///< the security of the level
            int         answer = WXL_XML_HANDLED;
        };

        const Host* g_host       = nullptr;
        bool        g_registered = false;

        std::deque<Word> g_words; ///< never moved: the lists point at them
        uint32_t         g_alive   = 0;
        uint32_t         g_version = 1; ///< one more each time the words change
        uint32_t         g_checked = 0; ///< the version whose `after` names were looked for

        std::unordered_map<uintptr_t, TypeWords>            g_types;
        std::vector<Level>                              g_open;
        std::unordered_map<void*, std::vector<Kept>>    g_whole;
        std::vector<Kept>                               g_done;
        struct Mark
        {
            uint64_t          number;
            wxl::stack::Noted at;
            bool              left = false; ///< a script error jumped over it
        };
        std::vector<Mark>                               g_marks;       ///< the calls of Marked, the innermost last
        uint64_t                                        g_number = 0; ///< the last one given to one of them
        void*                                           g_extra   = nullptr; ///< the object the client reads one more template into, for a word
        std::unordered_set<std::string>                 g_told;

        bool Serving() { return g_host && iface::IsMainThread(); }

        char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

        bool Same(const char* a, const char* b)
        {
            for (; *a && *b; ++a, ++b)
                if (Lower(*a) != Lower(*b)) return false;
            return *a == *b;
        }
        bool Same(const std::string& a, const std::string& b) { return Same(a.c_str(), b.c_str()); }

        uint32_t Hash(const char* text)
        {
            uint32_t hash = 2166136261u;
            for (; *text; ++text) hash = (hash ^ static_cast<uint8_t>(Lower(*text))) * 16777619u;
            return hash;
        }

        void TellOnce(const std::string& line)
        {
            if (g_told.size() < 256 && g_told.insert(line).second) WLOG_WARN("xml: %s", line.c_str());
        }

        const char* KindName(uint32_t kind) { return kind == WXL_XML_BLOCK ? "block" : "attribute"; }

        std::string Spelled(const Word& word)
        {
            return std::string(KindName(word.kind)) + " " + (word.path.empty() ? "" : word.path + "/") + word.name + " of " +
                   word.type;
        }

        /// Gives each live word its place in a moment: the order of the declarations, and a word after those its
        /// `after` names. False when the names make a loop: the ranks are then left as they were.
        bool Order()
        {
            const size_t          count = g_words.size();
            std::vector<uint32_t> rank(count, 0);
            std::vector<bool>     placed(count, false);
            uint32_t              next = 0;
            size_t                left = 0;
            for (const Word& word : g_words)
                if (!word.dead) ++left;
            while (left)
            {
                bool found = false;
                for (size_t i = 0; i < count && !found; ++i)
                {
                    const Word& word = g_words[i];
                    if (word.dead || placed[i]) continue;
                    bool waits = false;
                    for (const std::string& name : word.after)
                        for (size_t j = 0; j < count && !waits; ++j)
                            waits = j != i && !g_words[j].dead && !placed[j] && Same(g_words[j].name, name);
                    if (waits) continue;
                    placed[i] = true;
                    rank[i]   = next++;
                    --left;
                    found = true;
                }
                if (!found) return false;
            }
            for (size_t i = 0; i < count; ++i) g_words[i].rank = rank[i];
            return true;
        }

        /// One line for each `after` that names no word, once the extensions had their chance to declare it.
        void CheckAfterNames()
        {
            if (g_checked == g_version) return;
            g_checked = g_version;
            for (const Word& word : g_words)
            {
                if (word.dead) continue;
                for (const std::string& name : word.after)
                {
                    bool known = false;
                    for (const Word& other : g_words) known = known || (!other.dead && Same(other.name, name));
                    if (!known)
                        TellOnce("the " + Spelled(word) + " of '" + owners::Name(word.owner) + "' runs after '" + name +
                                 "', which nobody declared: ignored");
                }
            }
        }

        /// Whether two declarations are the same word but for their types.
        bool SameWord(const Word& a, const Word& b) { return a.kind == b.kind && Same(a.name, b.name) && Same(a.path, b.path); }

        /// The words of the class of `object`, found at its first object and again when the words changed.
        const TypeWords* WordsOf(void* object, uintptr_t type)
        {
            TypeWords& words = g_types[type];
            if (words.version == g_version) return &words;
            CheckAfterNames();
            words.version = g_version;
            words.attributes.clear();
            words.blocks.clear();
            words.pathed.clear();
            words.base = false;
            std::vector<const Word*> taken;
            for (const Word& word : g_words)
            {
                if (word.dead || !g_host->ObjectIs(object, word.type.c_str())) continue;
                // Two words the declarations could not tell apart (a type the client does not name): the first holds.
                const Word* held = nullptr;
                for (const Word* other : taken)
                    if (SameWord(*other, word)) held = other;
                if (held)
                {
                    TellOnce("the " + Spelled(word) + " of '" + owners::Name(word.owner) + "' meets the " + Spelled(*held) +
                             " of '" + owners::Name(held->owner) + "' on one widget: the first one holds");
                    continue;
                }
                taken.push_back(&word);
                words.base = words.base || word.when == WXL_XML_BASE;
                if (!word.steps.empty()) words.pathed.push_back(&word);
                else if (word.kind == WXL_XML_ATTRIBUTE) words.attributes.emplace(word.hash, &word);
                else words.blocks.emplace(word.hash, &word);
            }
            words.any = !taken.empty();
            return &words;
        }

        /// What the nodes the path leads to say for `word`, from `node` and step `at` on.
        void Follow(const Word* word, void* level, void* node, size_t at, std::vector<Said>& said)
        {
            if (at == word->steps.size())
            {
                if (word->kind == WXL_XML_ATTRIBUTE)
                {
                    if (const char* value = g_host->NodeAttribute(node, word->name.c_str()))
                        said.push_back(Said{ word, level, node, value });
                    return;
                }
                for (void* child = g_host->NodeFirstChild(node); child; child = g_host->NodeNext(child))
                {
                    const char* name = g_host->NodeName(child);
                    if (name && Same(name, word->name.c_str())) said.push_back(Said{ word, level, child, nullptr });
                }
                return;
            }
            for (void* child = g_host->NodeFirstChild(node); child; child = g_host->NodeNext(child))
            {
                const char* name = g_host->NodeName(child);
                if (name && Same(name, word->steps[at].c_str())) Follow(word, level, child, at + 1, said);
            }
        }

        const Copy* CopyNode(void* node, const Copy* parent, Tree& tree)
        {
            Copy& copy  = tree.nodes.emplace_back();
            copy.parent = parent;
            copy.from   = node;
            if (const char* name = g_host->NodeName(node)) copy.name = name;
            if (const char* text = g_host->NodeText(node)) copy.text = text;
            const char *key = nullptr, *value = nullptr;
            for (uint32_t i = 0; g_host->NodeAttributeAt(node, i, &key, &value); ++i)
                if (key && value) copy.attributes.emplace_back(key, value);
            const Copy** next = &copy.first;
            for (void* child = g_host->NodeFirstChild(node); child; child = g_host->NodeNext(child))
            {
                const Copy* const made = CopyNode(child, &copy, tree);
                *next                  = made;
                next                   = &const_cast<Copy*>(made)->next;
            }
            return &copy;
        }

        void* Name(const Copy* copy) { return copy ? reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(copy) | 1) : nullptr; }
        /// The copy an extension's node names; null for an element of the client.
        const Copy* Copied(const void* node)
        {
            const auto at = reinterpret_cast<uintptr_t>(node);
            return at & 1 ? reinterpret_cast<const Copy*>(at - 1) : nullptr;
        }

        /// From here on `kept` holds copies: the client frees the elements of a file at its end, which comes before Done
        /// when the file is loaded inside another load, and lends an element for one call on 64 bits. `tree` is the one
        /// of the level, made at the first of its words that waits.
        void Hold(Kept& kept, std::shared_ptr<const Tree>& tree)
        {
            if (!tree)
            {
                auto made = std::make_shared<Tree>();
                CopyNode(kept.level, nullptr, *made);
                tree = std::move(made);
            }
            const auto node = std::find_if(tree->nodes.begin(), tree->nodes.end(), [&](const Copy& copy) { return copy.from == kept.node; });
            kept.level = Name(&tree->nodes.front());
            kept.node  = Name(node == tree->nodes.end() ? nullptr : &*node);
            kept.tree  = tree;
        }

        /// Everything the level says of the words of its class, in the order of the words.
        void Read(const Level& level, std::vector<Said>& said)
        {
            const TypeWords& words = *level.words;
            if (!words.attributes.empty())
            {
                const char *name = nullptr, *value = nullptr;
                for (uint32_t i = 0; g_host->NodeAttributeAt(level.node, i, &name, &value); ++i)
                {
                    if (!name || !value) continue;
                    const auto range = words.attributes.equal_range(Hash(name));
                    for (auto it = range.first; it != range.second; ++it)
                        if (Same(it->second->name.c_str(), name)) said.push_back(Said{ it->second, level.node, level.node, value });
                }
            }
            if (!words.blocks.empty())
            {
                for (void* child = g_host->NodeFirstChild(level.node); child; child = g_host->NodeNext(child))
                {
                    const char* name = g_host->NodeName(child);
                    if (!name) continue;
                    const auto range = words.blocks.equal_range(Hash(name));
                    for (auto it = range.first; it != range.second; ++it)
                        if (Same(it->second->name.c_str(), name)) said.push_back(Said{ it->second, level.node, child, nullptr });
                }
            }
            for (const Word* word : words.pathed) Follow(word, level.node, level.node, 0, said);
            std::stable_sort(said.begin(), said.end(), [](const Said& a, const Said& b) { return a.word->rank < b.word->rank; });
        }

        void Invoke(void* context)
        {
            auto* call   = static_cast<Call*>(context);
            call->answer = call->word->fn(&call->head);
        }

        /// Inside the host's Run: the function, as its extension's code under the owners' guard.
        void Enter(void* context)
        {
            files::Naming(
                files::Told{ nullptr, nullptr, context },
                [](void* p) {
                    auto* const call = static_cast<Call*>(p);
                    if (!owners::Call(call->word->owner, call->word->name.c_str(), &Invoke, call)) call->answer = WXL_XML_HANDLED;
                },
                context);
        }

        /// Runs a word once; what it answered.
        int Run(const Word* word, uint64_t widget, void* level, void* node, const char* value, uint64_t taint, bool leaks,
                uint32_t flags, void* object = nullptr)
        {
            if (!g_host || word->dead || !owners::Running(word->owner)) return WXL_XML_HANDLED;
            Call call;
            call.head.structSize = sizeof(WXL_XmlCall);
            call.head.flags      = flags;
            call.head.widget     = widget;
            call.head.level      = static_cast<WXL_XmlNode>(level);
            call.head.node       = static_cast<WXL_XmlNode>(node);
            call.head.value      = value;
            call.head.user       = word->user;
            call.word            = word;
            call.object          = object;
            call.taint           = taint;
            g_host->Run(taint, leaks, &Enter, &call);
            return call.answer;
        }

        int Run(const Kept& kept, uint32_t flags)
        {
            return Run(kept.word, kept.widget, kept.level, kept.node, kept.hasValue ? kept.value.c_str() : nullptr, kept.taint,
                       false, flags);
        }

        Kept Keep(const Said& said, uint64_t widget, const Level& level)
        {
            Kept kept;
            kept.word     = said.word;
            kept.widget   = widget;
            kept.level    = said.level;
            kept.node     = said.node;
            kept.hasValue = said.value != nullptr;
            if (said.value) kept.value = said.value;
            kept.taint = level.taint;
            kept.mark  = level.mark;
            return kept;
        }

        void RunDone();

        /// The calls of Marked from the number `mark` on were jumped over by a script error: the levels read under
        /// them are not told to the end, and their objects are not made. When none of the host stands any more, the load is over
        /// and nothing of it is kept. Inside a load that goes on, a word at Done of a level that was read still waits
        /// with those of that load, as long as its widget lives.
        void Jumped(uint64_t mark)
        {
            std::erase_if(g_open, [mark](const Level& level) { return level.mark >= mark; });
            for (auto& [object, kept] : g_whole) std::erase_if(kept, [mark](const Kept& one) { return one.mark >= mark; });
            std::erase_if(g_whole, [](const auto& one) { return one.second.empty(); });
            if (g_marks.empty()) g_done.clear();
        }

        /// What every region reads of the level is read: its words at Base run.
        void Base(const Level& level)
        {
            std::vector<Said> said;
            Read(level, said);
            std::erase_if(said, [](const Said& one) { return one.word->when != WXL_XML_BASE; });
            if (said.empty()) return;
            const uint64_t widget = g_host->WidgetOf(level.object);
            if (!widget) return;
            for (const Said& one : said)
                Run(one.word, widget, one.level, one.node, one.value, level.taint, !level.ofTemplate, 0, level.object);
        }

        /// The level is over: its words at After run, with the ones at Base that did not, and the others are kept for
        /// their moment.
        void Close(const Level& level)
        {
            std::vector<Said> said;
            Read(level, said);
            if (level.based) std::erase_if(said, [](const Said& one) { return one.word->when == WXL_XML_BASE; });
            if (said.empty()) return;
            const uint64_t widget = g_host->WidgetOf(level.object);
            if (!widget) return;
            std::vector<Kept>        early;
            std::vector<const Word*> whole;
            std::shared_ptr<const Tree> tree;
            for (const Said& one : said)
            {
                if (one.word->when <= WXL_XML_AFTER) continue;
                if (one.word->when == WXL_XML_WHOLE)
                {
                    // What an earlier level said of this word is replaced, once, by all this level says. A template
                    // a word asked for comes after the levels it stands before: it replaces nothing.
                    std::vector<Kept>& kept = g_whole[level.object];
                    if (std::find(whole.begin(), whole.end(), one.word) == whole.end())
                    {
                        const bool held = std::any_of(kept.begin(), kept.end(), [&](const Kept& old) { return old.word == one.word; });
                        if (level.extra && held) continue;
                        whole.push_back(one.word);
                        std::erase_if(kept, [&](const Kept& old) { return old.word == one.word; });
                    }
                    kept.push_back(Keep(one, widget, level));
                    Hold(kept.back(), tree);
                }
                else if (one.word->flags & WXL_XML_EARLY) early.push_back(Keep(one, widget, level));
                else
                {
                    g_done.push_back(Keep(one, widget, level));
                    Hold(g_done.back(), tree);
                }
            }
            // A word may run scripts, which may make elements: nothing of the lists is held over a call.
            for (const Said& one : said)
                if (one.word->when <= WXL_XML_AFTER)
                    Run(one.word, widget, one.level, one.node, one.value, level.taint, !level.ofTemplate, 0, level.object);
            // Held before the first try: every try of a word is given the same node, which it may compare.
            for (Kept& kept : early)
            {
                if (!g_host) return;
                Hold(kept, tree);
                if (Run(kept, 0) == WXL_XML_NOT_YET && g_host) g_done.push_back(std::move(kept));
            }
        }

        void RunWhole(void* object)
        {
            const auto found = g_whole.find(object);
            if (found == g_whole.end()) return;
            std::vector<Kept> kept = std::move(found->second);
            g_whole.erase(found);
            std::stable_sort(kept.begin(), kept.end(), [](const Kept& a, const Kept& b) { return a.word->rank < b.word->rank; });
            for (const Kept& one : kept)
                if (g_host && g_host->WidgetAlive(one.widget)) Run(one, 0);
        }

        void RunDone()
        {
            // Levels nobody ended (an object whose class has an end the host does not know): not lost, only late.
            while (!g_open.empty())
            {
                const Level level = g_open.back();
                g_open.pop_back();
                Close(level);
                RunWhole(level.object);
            }
            while (!g_done.empty())
            {
                std::vector<Kept> waiting;
                waiting.swap(g_done);
                for (const Kept& one : waiting)
                    if (g_host && g_host->WidgetAlive(one.widget)) Run(one, WXL_XML_CALL_LAST);
            }
        }

        // ---- the table ------------------------------------------------------------------------------------------

        bool Fits(const char* text, bool needed)
        {
            if (!text || !*text) return !needed;
            return std::strlen(text) <= WXL_XML_MAX_NAME;
        }

        /// Whether one of the two types is the other or made from it; with a type the client does not name, whether
        /// they are the same name.
        bool Related(const std::string& a, const std::string& b)
        {
            if (Same(a, b)) return true;
            return g_host->TypeIs(a.c_str(), b.c_str()) == 1 || g_host->TypeIs(b.c_str(), a.c_str()) == 1;
        }

        int __cdecl ApiDeclare(const WXL_XmlWord* given)
        {
            if (!g_host) return WXL_E_UNSUPPORTED;
            const owners::Id owner = owners::Current();
            if (!Serving() || !owners::Running(owner)) return WXL_E_DENIED;
            if (!given || given->structSize < sizeof(WXL_XmlWord) || !given->fn || given->kind > WXL_XML_BLOCK ||
                given->when > WXL_XML_DONE || !Fits(given->type, true) || !Fits(given->name, true) || !Fits(given->path, false) ||
                (given->afterCount && !given->after) || ((given->flags & WXL_XML_EARLY) && given->when != WXL_XML_DONE) ||
                std::strchr(given->name, '/'))
                return WXL_E_INVALID_ARGUMENT;
            Word word;
            word.owner = owner;
            word.kind  = given->kind;
            word.type  = given->type;
            word.path  = given->path ? given->path : "";
            word.name  = given->name;
            word.when  = given->when;
            word.flags = given->flags;
            word.fn    = given->fn;
            word.user  = given->user;
            word.hash  = Hash(given->name);
            for (size_t at = 0; at < word.path.size();)
            {
                const size_t cut = std::min(word.path.find('/', at), word.path.size());
                if (cut == at) return WXL_E_INVALID_ARGUMENT;
                word.steps.push_back(word.path.substr(at, cut - at));
                at = cut + 1;
                if (at == word.path.size()) return WXL_E_INVALID_ARGUMENT;
            }
            for (uint32_t i = 0; i < given->afterCount; ++i)
            {
                if (!Fits(given->after[i], true)) return WXL_E_INVALID_ARGUMENT;
                word.after.push_back(given->after[i]);
            }
            for (const Word& held : g_words)
            {
                if (held.dead || !SameWord(held, word) || !Related(held.type, word.type)) continue;
                WLOG_WARN("xml: the %s is refused to '%s': '%s' holds it as the %s", Spelled(word).c_str(), owners::Name(owner),
                          owners::Name(held.owner), Spelled(held).c_str());
                return WXL_E_DENIED;
            }
            // Wherever it is said: the client reads its attributes and elements by name.
            if (!(word.flags & WXL_XML_TAKES_OVER) && g_host->ClientReads(word.kind, word.name.c_str()))
            {
                WLOG_WARN("xml: the %s is refused to '%s': the client reads it itself, and the declaration does not take it over",
                          Spelled(word).c_str(), owners::Name(owner));
                return WXL_E_DENIED;
            }
            g_words.push_back(std::move(word));
            if (!Order())
            {
                WLOG_WARN("xml: the %s is refused to '%s': the words it runs after run after it", Spelled(g_words.back()).c_str(),
                          owners::Name(owner));
                g_words.pop_back();
                return WXL_E_INVALID_ARGUMENT;
            }
            ++g_alive;
            if (g_alive == 1 && g_host->Listen) g_host->Listen(true);
            ++g_version;
            WLOG_DEBUG("xml: the %s declared by '%s'", Spelled(g_words.back()).c_str(), owners::Name(owner));
            return WXL_OK;
        }

        void* Raw(WXL_XmlNode node) { return const_cast<void*>(static_cast<const void*>(node)); }

        /// Whether the element is one the call that runs may read: in a word any it was led to, in a function of OnFile
        /// those of its file, outside every call none.
        bool Readable(WXL_XmlNode node)
        {
            if (!node || !Serving()) return false;
            const files::Told now = files::Now();
            return now.word || (now.file && files::CanRead(Raw(node)));
        }

        const char* __cdecl ApiNodeName(WXL_XmlNode node)
        {
            if (!Readable(node)) return nullptr;
            const Copy* const copy = Copied(node);
            return copy ? copy->name.c_str() : g_host->NodeName(Raw(node));
        }
        const char* __cdecl ApiNodeText(WXL_XmlNode node)
        {
            if (!Readable(node)) return nullptr;
            if (const Copy* const copy = Copied(node)) return copy->text.empty() ? nullptr : copy->text.c_str();
            return g_host->NodeText(Raw(node));
        }
        const char* __cdecl ApiNodeAttribute(WXL_XmlNode node, const char* name)
        {
            if (!name || !Readable(node)) return nullptr;
            const Copy* const copy = Copied(node);
            if (!copy) return g_host->NodeAttribute(Raw(node), name);
            for (const auto& [key, value] : copy->attributes)
                if (Same(key.c_str(), name)) return value.c_str();
            return nullptr;
        }
        int __cdecl ApiNodeAttributeAt(WXL_XmlNode node, uint32_t index, const char** name, const char** value)
        {
            const char *      n = nullptr, *v = nullptr;
            int               has  = 0;
            const Copy* const copy = Copied(node);
            if (!Readable(node)) has = 0;
            else if (!copy) has = g_host->NodeAttributeAt(Raw(node), index, &n, &v);
            else if (index < copy->attributes.size())
            {
                has = 1;
                n   = copy->attributes[index].first.c_str();
                v   = copy->attributes[index].second.c_str();
            }
            if (name) *name = has ? n : nullptr;
            if (value) *value = has ? v : nullptr;
            return has ? 1 : 0;
        }
        WXL_XmlNode __cdecl ApiNodeParent(WXL_XmlNode node)
        {
            if (!Readable(node) || files::TakenOut(Raw(node))) return nullptr;
            const Copy* const copy = Copied(node);
            return static_cast<WXL_XmlNode>(copy ? Name(copy->parent) : g_host->NodeParent(Raw(node)));
        }
        WXL_XmlNode __cdecl ApiNodeFirstChild(WXL_XmlNode node)
        {
            if (!Readable(node)) return nullptr;
            const Copy* const copy = Copied(node);
            return static_cast<WXL_XmlNode>(copy ? Name(copy->first) : g_host->NodeFirstChild(Raw(node)));
        }
        WXL_XmlNode __cdecl ApiNodeNext(WXL_XmlNode node)
        {
            if (!Readable(node) || files::TakenOut(Raw(node))) return nullptr;
            const Copy* const copy = Copied(node);
            return static_cast<WXL_XmlNode>(copy ? Name(copy->next) : g_host->NodeNext(Raw(node)));
        }

        /// The call whose function runs now, innermost: the only one a word may act through.
        bool Running(WXL_XmlCall* call)
        {
            const Call* const running = call && Serving() ? static_cast<const Call*>(files::Now().word) : nullptr;
            return running && &running->head == call;
        }

        /// A key or a value a word may give: not a table, not an object.
        bool Plain(const WXL_ScriptValue* value)
        {
            if (!value) return false;
            if (value->type == WXL_XML_GLOBAL) return value->bytes && value->size && value->size <= 1024;
            return value->type == 0 || value->type == 1 || value->type == 3 || value->type == 4 || value->type == WXL_SCRIPT_WIDGET;
        }

        int __cdecl ApiSecure(WXL_XmlCall* call) { return Running(call) && g_host->Secure() ? 1 : 0; }
        int __cdecl ApiSetField(WXL_XmlCall* call, WXL_Widget widget, const WXL_ScriptValue* key, const WXL_ScriptValue* value,
                                const char* scope)
        {
            if (!Running(call) || !widget || !Plain(key) || key->type == 0 || !Plain(value)) return 0;
            return g_host->SetField(widget, key, value, scope && *scope ? scope : nullptr) ? 1 : 0;
        }
        int __cdecl ApiMixin(WXL_XmlCall* call, WXL_Widget widget, const char* path, const char* scope, uint32_t flags)
        {
            if (!Running(call) || !widget || !path || !*path) return -1;
            return g_host->Mixin(widget, path, scope && *scope ? scope : nullptr, flags);
        }
        int __cdecl ApiAppend(WXL_XmlCall* call, WXL_Widget widget, const char* field, const WXL_ScriptValue* value, uint32_t flags)
        {
            if (!Running(call) || !widget || !field || !*field || !Plain(value) || value->type == 0) return -1;
            return g_host->Append(widget, field, value, flags);
        }
        WXL_Widget __cdecl ApiFieldWidget(WXL_XmlCall* call, WXL_Widget widget, const char* key)
        {
            return Running(call) && widget && key ? g_host->FieldWidget(widget, key) : 0;
        }
        int __cdecl ApiCallMethod(WXL_XmlCall* call, WXL_Widget widget, const char* method, const WXL_ScriptValue* values,
                                  uint32_t count, uint32_t flags)
        {
            if (!Running(call) || !widget || !method || !*method || (count && !values) || count > 64) return 0;
            for (uint32_t i = 0; i < count; ++i)
                if (!Plain(&values[i])) return 0;
            return g_host->CallMethod(widget, method, values, count, flags) ? 1 : 0;
        }

        /// The words of the template `name` for the object, the one it inherits first. `asked`: the security of the level that
        /// asks for it. False when it cannot be taken.
        bool ExtraLevel(void* object, uint64_t widget, const char* name, uint64_t asked, int depth)
        {
            uint64_t    taint = 0;
            void* const node  = g_host->TemplateTake(name, &taint);
            if (!node) return false;
            // A template of the client is read as whoever asks for it.
            if (!taint) taint = asked;
            // The whole text is one name, as for the client. It is the node's own: copied before a word runs.
            const char* const inherits = depth < 16 ? g_host->NodeAttribute(node, "inherits") : nullptr;
            if (inherits && *inherits) ExtraLevel(object, widget, std::string(inherits).c_str(), taint, depth + 1);
            // A word of an inherited template may have ended the widget.
            if (g_host && g_alive && g_host->WidgetAlive(widget))
            {
                Level level;
                level.object     = object;
                level.node       = node;
                level.words      = WordsOf(object, g_host->ClassOf(object));
                level.taint      = taint;
                level.ofTemplate = true;
                level.extra      = true;
                level.mark       = g_number;
                if (level.words->any) Close(level);
            }
            if (g_host) g_host->TemplateGive(name);
            return true;
        }

        int __cdecl ApiTemplate(WXL_XmlCall* call, const char* name)
        {
            if (!Running(call) || !name || !*name || std::strlen(name) > WXL_XML_MAX_NAME) return 0;
            const Call* const running = static_cast<const Call*>(files::Now().word);
            void* const       object  = running->object;
            if (!object || running->word->when > WXL_XML_AFTER || !g_host->WidgetAlive(call->widget)) return 0;
            if (g_host->ObjectIs(object, "Frame")) return 0;
            if (g_host->TemplateLoad)
            {
                void* const outer  = std::exchange(g_extra, object);
                int         loaded = 0;
                wxl::stack::Around([&] { loaded = g_host->TemplateLoad(call->widget, name); }, [outer] { g_extra = outer; });
                return loaded ? 1 : 0;
            }
            return ExtraLevel(object, call->widget, name, running->taint, 0) ? 1 : 0;
        }

        const WXL_XmlApi g_api = {
            sizeof(WXL_XmlApi), WXL_XML_API_VERSION, &ApiDeclare,        &ApiNodeName,   &ApiNodeText,
            &ApiNodeAttribute,  &ApiNodeAttributeAt, &ApiNodeParent,     &ApiNodeFirstChild, &ApiNodeNext,
            &ApiSecure,         &ApiSetField,        &ApiMixin,          &ApiAppend,     &ApiFieldWidget,
            &ApiCallMethod,     &ApiTemplate,        &files::OnFile,     &files::NodeSetName, &files::NodeSetText,
            &files::NodeSetAttribute, &files::NodeAdd, &files::NodeCopy, &files::NodeMove, &files::NodeRemove,
            &files::OnSource,   &files::SourceSetText,
        };

        /// A disabled extension's words are gone: they run no more, and their names are free again.
        uint32_t TakeBack(owners::Id owner)
        {
            uint32_t taken = 0;
            for (Word& word : g_words)
                if (word.owner == owner && !word.dead)
                {
                    word.dead = true;
                    ++taken;
                }
            if (!taken) return 0;
            g_alive -= taken;
            ++g_version;
            Order();
            if (!g_alive && g_host && g_host->Listen)
            {
                // Nothing is told from here on, the end of the load that runs included: nothing waits for it.
                g_open.clear();
                g_whole.clear();
                g_done.clear();
                g_host->Listen(false);
            }
            return taken;
        }
    }

    void Bind(const Host* host)
    {
        g_host = host;
        if (host && !g_registered)
        {
            g_registered = true;
            owners::OnDisable("words of the interface files", &TakeBack);
        }
        files::Bind(host);
    }

    const WXL_XmlApi* Api() { return &g_api; }

    bool Idle() { return g_alive == 0; }

    void LevelBegan(void* object, uintptr_t type, void* node)
    {
        if (!g_alive || !g_host || !object || !node) return;
        const TypeWords* words = WordsOf(object, type);
        if (!words->any) return;
        Level level;
        level.object = object;
        level.node   = node;
        level.words  = words;
        level.extra  = object == g_extra;
        level.mark   = g_number;
        level.mute   = !g_host->LevelTaint(node, &level.taint, &level.ofTemplate);
        if (level.mute) TellOnce("the client gives no security for the level of a widget: its words do not run");
        g_open.push_back(level);
    }

    void LevelBase(void* object, void* node)
    {
        for (size_t i = g_open.size(); i-- > 0;)
        {
            if (g_open[i].object != object || g_open[i].node != node) continue;
            if (g_open[i].based) return;
            g_open[i].based = true;
            // A word may make elements: the list is not held over its call.
            const Level level = g_open[i];
            if (level.words->base && !level.mute) Base(level);
            return;
        }
    }

    void TemplateReleased(void* node)
    {
        if (g_open.empty() || !node) return;
        // A template is held by one reader at a time, so one level at most is being read on it.
        for (size_t i = g_open.size(); i-- > 0;)
        {
            if (g_open[i].node != node) continue;
            const Level level = g_open[i];
            g_open.erase(g_open.begin() + static_cast<ptrdiff_t>(i));
            Close(level);
            break;
        }
    }

    void LevelEnded(void* object, void* node)
    {
        const auto place = [object, node](bool closing) {
            for (size_t i = g_open.size(); i-- > 0;)
                if (g_open[i].object == object && g_open[i].node == node && g_open[i].closing == closing) return i;
            return g_open.size();
        };
        size_t at = place(false);
        if (at == g_open.size()) return;
        // It stays open while its words run: a template one of them asks for is not the last level of the widget.
        g_open[at].closing = true;
        const Level level  = g_open[at];
        if (!level.mute) Close(level);
        at = place(true);
        if (at == g_open.size()) return;
        g_open.erase(g_open.begin() + static_cast<ptrdiff_t>(at));
        if (!g_host || !g_whole.count(object) || g_host->ObjectIs(object, "Animation")) return;
        for (const Level& other : g_open)
            if (other.object == object) return;
        RunWhole(object);
    }

    void ObjectLoaded(void* object)
    {
        if (g_open.empty() && g_whole.empty()) return;
        for (size_t i = 0; g_host && !g_host->tellsEnds && i < g_open.size();)
        {
            if (g_open[i].object != object)
            {
                ++i;
                continue;
            }
            const Level level = g_open[i];
            g_open.erase(g_open.begin() + static_cast<ptrdiff_t>(i));
            Close(level);
            i = 0; // the word may have opened and closed others
        }
        RunWhole(object);
    }

    void BeforeOnLoad()
    {
        if (g_done.empty()) return;
        std::vector<Kept> waiting;
        waiting.swap(g_done);
        std::vector<Kept> still;
        for (Kept& one : waiting)
        {
            const bool early = (one.word->flags & WXL_XML_EARLY) != 0;
            if (!g_host) return;
            if (early && (!g_host->WidgetAlive(one.widget) || Run(one, 0) != WXL_XML_NOT_YET)) continue;
            still.push_back(std::move(one));
        }
        // What the tries added waits after what waited before.
        still.insert(still.end(), std::make_move_iterator(g_done.begin()), std::make_move_iterator(g_done.end()));
        g_done = std::move(still);
    }

    void Marked(Around around, void (*fn)(void*), void* context)
    {
        const volatile char place  = 0;
        const uint64_t      number = ++g_number;
        uint64_t            jumped = 0;
        while (!g_marks.empty() && (g_marks.back().left || !g_marks.back().at.Stands()))
        {
            jumped = g_marks.back().number;
            g_marks.pop_back();
        }
        if (jumped) Jumped(jumped);
        g_marks.push_back(Mark{ number, wxl::stack::Noted(&place) });

        bool returned = false;
        wxl::stack::Around([&] { fn(context), returned = true; },
                           [&] {
                               for (Mark& mark : g_marks)
                                   if (!returned && mark.number == number) mark.left = true;
                           });

        size_t at = g_marks.size();
        while (at > 0 && g_marks[at - 1].number != number) --at;
        // The interface ended meanwhile: nothing here is its business any more.
        if (at == 0) return;
        jumped = at < g_marks.size() ? g_marks[at].number : 0;
        g_marks.erase(g_marks.begin() + static_cast<ptrdiff_t>(at), g_marks.end());
        if (jumped) Jumped(jumped);
        g_marks.pop_back();
        if (around == Around::Scope && g_marks.empty() && (!g_done.empty() || !g_open.empty())) RunDone();
    }

    void LoadEnded(bool whole)
    {
        g_open.clear();
        g_whole.clear();
        if (whole) RunDone();
        else g_done.clear();
    }

    void ObjectGone(void* object)
    {
        if (!g_open.empty()) std::erase_if(g_open, [object](const Level& level) { return level.object == object; });
        if (!g_whole.empty()) g_whole.erase(object);
    }

    void InterfaceEnded()
    {
        g_open.clear();
        g_whole.clear();
        g_done.clear();
        g_marks.clear();
    }

    void MethodRaised(uint64_t widget, const char* method, const char* text)
    {
        const WXL_ScriptApi* const script = script::Api();
        const char* const          type   = script->WidgetType(widget);
        // One without a name is placed by the nearest parent that has one.
        std::string who   = std::string("a ") + (type ? type : "widget that is gone");
        bool        named = false;
        char        name[128];
        uint64_t    at = widget;
        for (int up = 0; at && !named && up < 16; ++up, at = script->WidgetParent(at))
            if (script->WidgetName(at, name, sizeof name))
            {
                who += (up ? std::string(" in '") : std::string(" '")) + name + "'";
                named = true;
            }
        TellOnce(std::string(method) + " of " + who + " raised a script error: " + (text ? text : "?"));
    }

    uint32_t Words() { return g_alive; }
    uint32_t OpenLevels() { return static_cast<uint32_t>(g_open.size()); }
    uint32_t Waiting() { return static_cast<uint32_t>(g_done.size()); }

    void Forget()
    {
        g_host = nullptr;
        g_words.clear();
        g_alive = 0;
        ++g_version;
        g_types.clear();
        g_open.clear();
        g_whole.clear();
        g_done.clear();
        g_marks.clear();
        g_extra   = nullptr;
        g_told.clear();
        files::Forget();
    }
}
