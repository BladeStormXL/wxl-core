// SPDX-License-Identifier: GPL-3.0-or-later
// What a 64-bit client gives the DLL it loads as WarcraftXL.dll: the table of ext_host_start, and the tables it
// answers by name behind `get`. The layouts are declared here, not included from the client: this file is the only
// one that names a member of them, and the rest of the host calls the functions of wxl::host::client below. A member
// the client renames is then renamed here alone; a layout that moves stops the build at the sizes.
//
// Every function of every table is called on the main thread, the one that called ext_host_start; from another one
// the client does nothing and answers 0, null or -1. Two are for any thread: `read` and `exists` of "files". The
// functions given to `set_resolver` and `set_provider` of "files" are called by the client on any thread. What
// `get` answered works until the call of the closing stage has returned (until ext_host_stop when that stage is never
// told): the tables are then let go (Release), and each function below does nothing and answers 0, null, or what it
// says.

#pragma once

#include <cstddef>
#include <cstdint>

extern "C"
{
    /// The table of one extension in the client's world of entities. The host opens one, its own, for the events of
    /// the world, and one for each extension that asks for its own (wxl.ecs), which calls it directly; of its
    /// functions the host calls on_life and self alone, and the others are slots here.
    struct ext_api;

    /// What the client tells a function given to on_life: a world entered or left (no entity), or entities that
    /// entered or left it.
    struct ext_life
    {
        uint32_t        struct_size;
        uint32_t        event;
        uint32_t        count;
        uint32_t        map_id;
        const uint64_t* entities;
        void*           user;
        const ext_api*  api;
    };

    struct ext_api
    {
        uint32_t abi;
        uint32_t struct_size;
        void*    host;
        void*    setup[4]; ///< component_register, component_find, phase, system_create
        int32_t (*on_life)(const ext_api* api, uint32_t kinds, void (*fn)(const ext_life* life), void* user);
        void*    on_field;
        uint64_t (*self)(const ext_api* api);
        void*    rest[14]; ///< entity_of to find_table
    };

    struct ext_host_api
    {
        uint32_t struct_size;
        uint32_t abi;
        const ext_api* (*open)(const char* name);
        void (*close)(const ext_api* table);
        int32_t (*is_running)(const ext_api* table);
        void (*set_call)(int32_t (*call)(const ext_api* table, void (*thunk)(void* data), void* data));
        void (*set_log)(void (*log)(const ext_api* table, const char* name, int32_t level, const char* text));
        void (*set_frame)(void (*frame)(void));
        int32_t (*in_host_code)(void);
        void (*set_stage)(void (*stage)(uint32_t stage));
        const void* (*get)(const char* name, uint32_t version);
    };

    /// A function the client calls from its Lua, on a frame of its own: the arguments are 1 to top, the answer how
    /// many values from the top are its results, or -1 to raise the value on top as a script error.
    using ext_lua_fn = int (*)(void* state, void* user);

    struct ext_lua_api
    {
        uint32_t struct_size;
        uint32_t version;
        void* (*state)(void);
        int (*top)(void* state);
        void (*set_top)(void* state, int index);
        int (*check_stack)(void* state, int extra);
        int (*type)(void* state, int index);
        int (*to_boolean)(void* state, int index);
        double (*to_number)(void* state, int index);
        const char* (*to_lstring)(void* state, int index, size_t* length);
        int (*next)(void* state, int index);
        void (*raw_geti)(void* state, int index, int n);
        void (*raw_set)(void* state, int index);
        void (*set_field)(void* state, int index, const char* key);
        void (*push_nil)(void* state);
        void (*push_boolean)(void* state, int value);
        void (*push_number)(void* state, double value);
        void (*push_lstring)(void* state, const char* bytes, size_t length);
        void (*create_table)(void* state, int array, int records);
        void (*error)(void* state, const char* message);
        int (*protect)(void* state, int args, ext_lua_fn fn, void* user);
        int (*is_secure)(void* state);
        void (*as_own)(void (*fn)(void* user), void* user);
    };

    struct ext_interface_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*register_function)(const char* name, ext_lua_fn fn, void* user);
        void (*set_event_names)(void (*fn)(uint32_t where, const char* const** names, uint32_t* count));
        int32_t (*event_index)(const char* name, int32_t hint);
        void (*signal_event)(void* state, uint32_t index, int count);
        void (*set_load)(void (*fn)(uint32_t where, int after, const char* toc, const char* addon));
        void (*execute)(const char* source, const char* name);
    };

    struct ext_net_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint32_t (*first_opcode)(void);
        void (*set_receive)(int (*fn)(uint32_t opcode, uint32_t time, const uint8_t* body, uint32_t size));
        int (*connected)(void);
        int (*send)(uint32_t opcode, const void* body, uint32_t size);
        void (*set_character_create)(void (*fn)(void));
    };

    /// Writes another name into `other` (`size` bytes) and answers nonzero for the client to look for that one.
    using ext_file_resolver = int (*)(const char* name, char* other, uint32_t size);

    /// Answers nonzero when the file `name` is its own, after one call of `write` with all its bytes, none for an
    /// empty file. `write` is null when the client only asks whether the file exists.
    using ext_file_provider = int (*)(const char* name, void (*write)(void* user, const void* bytes, uint32_t size),
                                      void* user);

    /// `set_provider` came after the others: a table of 32 bytes ends before it.
    struct ext_files_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*read)(const char* name, uint32_t flags, uint32_t max_size,
                    void (*write)(void* user, const void* bytes, uint32_t size), void* user);
        int (*exists)(const char* name, uint32_t flags);
        void (*set_resolver)(ext_file_resolver fn);
        void (*set_provider)(ext_file_provider fn);
    };
}

static_assert(sizeof(void*) == 8, "the tables are a 64-bit client's");
static_assert(sizeof(ext_host_api) == 80 && offsetof(ext_host_api, get) == 72);
static_assert(sizeof(ext_life) == 40 && offsetof(ext_life, entities) == 16);
static_assert(sizeof(ext_api) == 184 && offsetof(ext_api, on_life) == 48 && offsetof(ext_api, self) == 64);
static_assert(sizeof(ext_lua_api) == 176 && offsetof(ext_lua_api, as_own) == 168);
static_assert(sizeof(ext_interface_api) == 56);
static_assert(sizeof(ext_net_api) == 48);
static_assert(sizeof(ext_files_api) == 40 && offsetof(ext_files_api, set_resolver) == 24 &&
              offsetof(ext_files_api, set_provider) == 32);

namespace wxl::host::client
{
    constexpr uint32_t kAbi = 1;

    /// The version each table is asked for, and carries.
    constexpr uint32_t kLuaVersion = 1, kInterfaceVersion = 2, kNetVersion = 1, kFilesVersion = 2;

    /// Stages of the client's start and end, told once each; a number not known is ignored.
    constexpr uint32_t kStageArchives = 1; ///< the archives are about to be opened
    constexpr uint32_t kStageEngine   = 2; ///< the engine starts: archives and settings are read, no graphics device yet
    constexpr uint32_t kStageClosing  = 3; ///< the client ends: the device, the interface and the archives still answer

    /// The tables, null for one this client lacks; set by Bind.
    inline const ext_host_api*      g_host      = nullptr;
    inline const ext_lua_api*       g_lua       = nullptr;
    inline const ext_interface_api* g_interface = nullptr;
    inline const ext_net_api*       g_net       = nullptr;
    inline const ext_files_api*     g_files     = nullptr;

    /// Whether `api` is a table this host can work with: its abi, and long enough to hold `get`.
    inline bool Accepts(const ext_host_api* api)
    {
        return api && api->abi == kAbi && api->struct_size >= sizeof(ext_host_api);
    }

    /// One table of the client: null when it has none of that name and version, one that carries another version,
    /// or a shorter one than `least` bytes, which is the whole table as declared here unless said.
    template <class Table>
    const Table* Get(const char* name, uint32_t version, size_t least = sizeof(Table))
    {
        const auto* table = static_cast<const Table*>(g_host->get(name, version));
        return table && table->version == version && table->struct_size >= least ? table : nullptr;
    }

    inline void Bind(const ext_host_api* api)
    {
        g_host      = api;
        g_lua       = Get<ext_lua_api>("lua", kLuaVersion);
        g_interface = Get<ext_interface_api>("interface", kInterfaceVersion);
        g_net       = Get<ext_net_api>("net", kNetVersion);
        // Taken without its last function too: HasProvider says which.
        g_files     = Get<ext_files_api>("files", kFilesVersion, offsetof(ext_files_api, set_provider));
    }

    /// Lets go of the tables behind `get`: none is read from here on.
    inline void Release() { g_lua = nullptr, g_interface = nullptr, g_net = nullptr, g_files = nullptr; }

    inline void Unbind()
    {
        Release();
        g_host = nullptr;
    }

    /// Where the lines of the client's extension tables go; null: the client's own file. `fn` runs on any thread,
    /// two at once, and `table` is an address and nothing more.
    inline void SetLog(void (*fn)(const ext_api* table, const char* name, int32_t level, const char* text))
    {
        g_host->set_log(fn);
    }

    inline void SetStage(void (*fn)(uint32_t)) { g_host->set_stage(fn); }
    inline void SetFrame(void (*fn)(void)) { g_host->set_frame(fn); }

    /// Every call of the client into a table goes through `fn`, one call for one batch of rows, of lives or of field
    /// changes: it calls thunk(data) and answers 1, or 0 when the extension of that table faulted. `table` is an
    /// address to tell the tables apart. Null: the client just calls.
    inline void SetCall(int32_t (*fn)(const ext_api* table, void (*thunk)(void* data), void* data))
    {
        g_host->set_call(fn);
    }

    /// Whether a function of an extension table runs on the calling thread. Any thread.
    inline bool InHostCode() { return g_host && g_host->in_host_code() != 0; }

    namespace tables
    {
        /// What a table must be for an extension to call it: this abi, and at least as long as declared here.
        inline bool Accepts(const ext_api* table)
        {
            return table->abi == kAbi && table->struct_size >= sizeof(ext_api);
        }

        /// One table under `name` ([a-z0-9_-], 1 to 31 characters, not open yet); null otherwise.
        inline const ext_api* Open(const char* name) { return g_host ? g_host->open(name) : nullptr; }

        /// The client removes what the table registered, at once outside a phase of its frame, at the next frame
        /// inside one, and calls nothing of it again, from the call on. The table is not used after, but for a line
        /// logged from another thread, which the client drops.
        inline void Close(const ext_api* table) { if (g_host && table) g_host->close(table); }
    }

    namespace world
    {
        /// The events of on_life.
        constexpr uint32_t kWorldEnter = 1, kEnter = 2, kLeave = 3, kWorldLeave = 4;
        /// The kind of a player, this client's and the others'.
        constexpr uint32_t kKindPlayer = 1u << 4;

        /// One event of the world: `self` says whether the player of this client is among the entities of a kEnter
        /// or a kLeave.
        using Watcher = void (*)(uint32_t event, uint32_t mapId, bool self);

        inline const ext_api* g_table   = nullptr;
        inline Watcher        g_watcher = nullptr;

        inline void OnLife(const ext_life* life)
        {
            if (!life || !g_table || !g_watcher) return;
            bool self = false;
            if (life->event == kEnter || life->event == kLeave)
            {
                const uint64_t own = g_table->self(g_table);
                for (uint32_t i = 0; own && !self && i < life->count; ++i) self = life->entities[i] == own;
            }
            g_watcher(life->event, life->map_id, self);
        }

        /// Opens the host's own table and has `fn` told the worlds and the players that enter and leave them, from
        /// the next frame on. Outside any callback of a table. False when the client opens none, opens one of another
        /// abi or too short to hold `self`, or refuses the watch: nothing is left open then.
        inline bool Watch(const char* name, Watcher fn)
        {
            const ext_api* table = g_host->open(name);
            if (!table) return false;
            if (table->abi == kAbi && table->struct_size >= offsetof(ext_api, self) + sizeof(table->self) &&
                table->on_life(table, kKindPlayer, &OnLife, nullptr) == 0)
            {
                g_table   = table;
                g_watcher = fn;
                return true;
            }
            g_host->close(table);
            return false;
        }

        /// Closes the table: the client calls nothing of it again. Never from inside one of its own callbacks, where
        /// the client only notes the close and goes on with the batch it is in.
        inline void Close()
        {
            if (g_table) g_host->close(g_table);
            g_table   = nullptr;
            g_watcher = nullptr;
        }
    }

    namespace lua
    {
        using Function = ext_lua_fn;

        inline void* State() { return g_lua ? g_lua->state() : 0; }
        inline int   Top(void* s) { return g_lua ? g_lua->top(s) : 0; }
        inline void  SetTop(void* s, int index) { if (g_lua) g_lua->set_top(s, index); }
        inline int   CheckStack(void* s, int extra) { return g_lua ? g_lua->check_stack(s, extra) : 0; }
        inline int   Type(void* s, int index) { return g_lua ? g_lua->type(s, index) : 0; }
        inline int   ToBoolean(void* s, int index) { return g_lua ? g_lua->to_boolean(s, index) : 0; }
        inline double ToNumber(void* s, int index) { return g_lua ? g_lua->to_number(s, index) : 0; }
        inline const char* ToLString(void* s, int index, size_t* length) { return g_lua ? g_lua->to_lstring(s, index, length) : 0; }
        inline int   Next(void* s, int index) { return g_lua ? g_lua->next(s, index) : 0; }
        inline void  RawGetI(void* s, int index, int n) { if (g_lua) g_lua->raw_geti(s, index, n); }
        inline void  RawSet(void* s, int index) { if (g_lua) g_lua->raw_set(s, index); }
        inline void  PushNil(void* s) { if (g_lua) g_lua->push_nil(s); }
        inline void  PushBoolean(void* s, int value) { if (g_lua) g_lua->push_boolean(s, value); }
        inline void  PushNumber(void* s, double value) { if (g_lua) g_lua->push_number(s, value); }
        inline void  PushLString(void* s, const char* bytes, size_t length) { if (g_lua) g_lua->push_lstring(s, bytes, length); }
        inline void  CreateTable(void* s, int array, int records) { if (g_lua) g_lua->create_table(s, array, records); }

        /// Raises a script error whose message starts with the "file:line:" of the script that called the registered
        /// function; it does not return. Only from inside Protect.
        inline void Error(void* s, const char* message) { if (g_lua) g_lua->error(s, message); }

        /// Calls fn(state, user) in a protected call, through a function of the client's own code. The top `args`
        /// values are its arguments and are removed. Answers the number of results, now on top, or -1 with the error
        /// value on top: a script error raised in `fn`, an answer of -1 from it (the value on its top is the error),
        /// or more results than its stack holds. A wrong use (no function, `args` under 0 or above the top) answers
        /// -1 with a message on top and calls nothing. An error's jump crosses the frames of `fn`. The taint is left
        /// as found.
        inline int Protect(void* s, int args, Function fn, void* user) { return g_lua ? g_lua->protect(s, args, fn, user) : 0; }

        /// Nonzero when no addon's taint is on the code that runs.
        inline int IsSecure(void* s) { return g_lua ? g_lua->is_secure(s) : 0; }

        /// Runs fn(user) as the client's own code: the taint set aside, unable to rise while it runs, then put back
        /// as found. `fn` must return: a script error that left it would leave the taint aside.
        inline void AsOwn(void (*fn)(void*), void* user) { if (g_lua) g_lua->as_own(fn, user); }
    }

    namespace ui
    {
        /// The values of `where`, the same as the wxl.interface service's.
        constexpr uint32_t kGlue = 1, kGame = 2, kAddon = 4;

        /// A global function in every script context from now on, the one in place included; the client writes it
        /// again, over its own functions, before the first file of each glue and game load. The client calls
        /// fn(state, user) from a function of its own, unprotected: Protect is the first thing `fn` does. An answer of
        /// -1 raises the value on top as the script error.
        inline int RegisterFunction(const char* name, lua::Function fn, void* user)
        {
            return g_interface ? g_interface->register_function(name, fn, user) : 0;
        }
        /// `fn` sees each table of event names before the client makes its events of it, and may put a longer one
        /// in place, the client's names first and unmoved: the same pointers. A table that does not follow this is
        /// refused whole. The client copies the added names during the call. Null: none.
        inline void SetEventNames(void (*fn)(uint32_t where, const char* const** names, uint32_t* count))
        {
            if (g_interface) g_interface->set_event_names(fn);
        }
        inline int32_t EventIndex(const char* name, int32_t hint) { return g_interface ? g_interface->event_index(name, hint) : -1; }
        /// On the stack the event's name then its arguments, `count` counting both; they stay there.
        inline void SignalEvent(void* s, uint32_t index, int count) { if (g_interface) g_interface->signal_event(s, index, count); }
        /// `fn` is called before the first file of a load (`after` 0) and after its last (1), as the client's own
        /// code. Null: none.
        inline void SetLoad(void (*fn)(uint32_t where, int after, const char* toc, const char* addon))
        {
            if (g_interface) g_interface->set_load(fn);
        }
        inline void Execute(const char* source, const char* name) { if (g_interface) g_interface->execute(source, name); }
    }

    namespace net
    {
        inline uint32_t FirstOpcode() { return g_net ? g_net->first_opcode() : 0; }
        /// `fn` gets every whole message from FirstOpcode() on, its body after the opcode; nonzero: taken. Null: none.
        inline void SetReceive(int (*fn)(uint32_t opcode, uint32_t time, const uint8_t* body, uint32_t size))
        {
            if (g_net) g_net->set_receive(fn);
        }
        inline int Connected() { return g_net ? g_net->connected() : 0; }
        /// The longest body Send takes: with the opcode, what a size on two bytes can say.
        constexpr uint32_t kSendMax = 0x7FFB;
        /// 1, or 0 when not connected or when the body is longer than kSendMax.
        inline int Send(uint32_t opcode, const void* body, uint32_t size) { return g_net ? g_net->send(opcode, body, size) : 0; }
    }

    namespace files
    {
        enum : int { kOk = 0, kNotFound = 1, kTooLarge = 2, kNotRead = 3 };

        /// For Read and Exists: the file of this very name, the resolver of names not asked.
        constexpr uint32_t kRaw = 1;
        /// The size of `other` in a resolver of names.
        constexpr uint32_t kNameSize = 260;

        /// The whole file in one call of `write`, none for an empty file; with no flag, the copy the client itself
        /// would open. Any thread. `write` runs while the client reads: it raises no script error and calls no
        /// function of the client.
        inline int Read(const char* name, uint32_t flags, uint32_t maxSize, void (*write)(void*, const void*, uint32_t),
                        void* user)
        {
            return g_files ? g_files->read(name, flags, maxSize, write, user) : kNotFound;
        }
        /// Nonzero when the client would find the file. Any thread.
        inline int Exists(const char* name, uint32_t flags) { return g_files ? g_files->exists(name, flags) : 0; }
        /// One resolver for every name the client looks for without naming an archive, but the code of the interface
        /// (Interface\FrameXML, Interface\GlueXML), a read with kRaw and what a resolver or a provider asks itself. It
        /// runs on any thread, two at once. Null: none. Main thread, never from a resolver or a provider; it returns
        /// once no thread is inside the one in place before.
        inline void SetResolver(ext_file_resolver fn) { if (g_files) g_files->set_resolver(fn); }

        /// Whether this client's table has SetProvider.
        inline bool HasProvider() { return g_files && g_files->struct_size >= sizeof(ext_files_api); }
        /// One provider, asked for the same names after the resolver, with the name it gave, before the disk and the
        /// archives. It runs on any thread, two at once, and the client copies the bytes during its call of `write`.
        /// Null: none. Main thread, never from a resolver or a provider; it returns once no thread is inside the one
        /// in place before.
        inline void SetProvider(ext_file_provider fn) { if (HasProvider()) g_files->set_provider(fn); }
    }
}
