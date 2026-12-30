// SPDX-License-Identifier: GPL-3.0-or-later
// What a 64-bit client gives the DLL it loads as WarcraftXL64.dll: the table of ext_host_start, and the tables it
// answers by name behind `get`. The layouts are declared here, not included from the client: this file is the only
// one that names a member of them, and the rest of the host calls the functions of wxl::host::client below. A member
// the client renames is then renamed here alone; a layout that moves stops the build at the sizes.
//
// Every function of every table is called on the main thread, the one that called ext_host_start; from another one
// the client does nothing and answers 0, null or -1. Some are for any thread: `read`, `exists`, `list` and `number` of "files", and so
// is every function of "progress" and of "rows", but for the last three of "rows": two threads at once. The functions given to
// `set_resolver` and `set_provider` of "files" are called by the client on any thread. What `get` answered works until the call of the closing stage has
// returned (until ext_host_stop when that stage is never told): the tables are then let go (Release), and each
// function below does nothing and answers 0, null, or what it says.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "common/Standing.hpp"
#include "runtime/Owners.hpp"

extern "C"
{
    /// The table of one extension in the client's world of entities. The host opens one, its own, for the events of
    /// the world, and one for each extension that asks for its own (wxl.ecs), which calls it directly; of its
    /// functions the host calls on_life, self and log alone, and the others are slots here.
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
        void*    middle[11]; ///< entity_of to unset
        void (*log)(const ext_api* api, int32_t level, const char* text); ///< any thread; 0 info, 1 warning, 2 error
        void*    rest[2]; ///< last_error, find_table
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
        const char* (*language)(void);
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
        /* Of a table that holds get_global: code found clean that `fn` ended tainted, by a result or by an error, is
           left with that taint, and code found tainted keeps its own; the rest of the taint state goes back as found. A
           shorter table puts all of it back as found. Where no taint rises, as in as_own, none is left either. */
        int (*protect)(void* state, int args, ext_lua_fn fn, void* user);
        int (*is_secure)(void* state);
        void (*as_own)(void (*fn)(void* user), void* user);
        // These five came after the others: a table of 176 bytes ends before them. keep_function takes a function,
        // and a table or a userdata whose metatable has a `__call` that is a function.
        uint64_t (*keep_function)(void* state, int index);
        int (*call_function)(uint64_t kept, int (*push)(void* state, void* user), void* user);
        void (*drop_function)(uint64_t kept);
        /* 1 when the value at `index` is the very one `kept` keeps. Raises nothing, leaves the security as it was. */
        int (*is_function)(uint64_t kept, void* state, int index);
        /* call_function, with the values of `from` from `first` to its top passed after those `push` pushed, as they
           are. `first` counts from 1; below 1, or a `from` of another script context: 0, nothing called. */
        int (*forward_function)(uint64_t kept, int (*push)(void* state, void* user), void* user, void* from, int first);
        /* This one came after them: a table of 216 bytes ends before it. Pushes the value of the global `name` of the
           context, read raw, and answers its Lua type; an absent one: nil pushed, 0. It takes one free slot and raises
           nothing. -1 with nothing pushed: no memory for the name, a null name, a state that is not of the context in
           place. A value an addon wrote tells its taint to the code that runs, as a read by a script does. */
        int (*get_global)(void* state, const char* name);
    };

    /// The widgets of the interface as handles: a handle is never given again to another object.
    /// What a character of a window looks like: the numbers of a mirror image, in the order of its message.
    struct ext_model_outfit
    {
        uint32_t struct_size;
        uint32_t display; ///< the models it is for
        uint32_t race, sex, class_id;
        uint32_t skin, face, hair_style, hair_colour, facial_hair;
        uint32_t items[11]; ///< item displays
    };
    struct ext_widgets_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint64_t (*from_script)(void* state, int index);
        int (*push)(void* state, uint64_t widget);
        int (*alive)(uint64_t widget);
        const char* (*type)(uint64_t widget);
        int (*is_type)(uint64_t widget, const char* type);
        const char* (*name)(uint64_t widget);
        uint64_t (*parent)(uint64_t widget);
        int (*shown)(uint64_t widget);
        int (*visible)(uint64_t widget);
        int (*rect)(uint64_t widget, float* left, float* bottom, float* width, float* height);
        float (*scale)(uint64_t widget);
        float (*alpha)(uint64_t widget);
        // These came after the others: a table of 104 bytes ends before them.
        uint64_t (*mouse_focus)(void);
        // These came later still: a table of 112 bytes ends before them, one of 128 before the third, one of 136 before the two after,
        // one of 152 before the rest.
        uint64_t (*tooltip_line)(uint64_t tooltip, uint32_t line, int right);
        /// fn is told the size of a tooltip before its layout: it changes that tooltip and its lines, nothing else.
        int (*set_tooltip_sized)(void (*fn)(uint64_t tooltip));
        /// fn is told each number that died. No function of any table answers on the main thread until it returns.
        int (*set_ended)(void (*fn)(uint64_t widget));
        /// Of a model frame. Both may run the OnUpdateModel of the frame before they return.
        int (*set_model_display)(uint64_t widget, uint32_t display); ///< 0 empties it
        int (*set_model_outfit)(uint64_t widget, const ext_model_outfit* outfit); ///< copied and kept with the frame; null takes it off
        int (*set_model_animation)(uint64_t widget, int32_t animation, int32_t variation); ///< kept with the frame; -1: it stands
        /// fn is told each model of a frame that can be drawn, once and before the picture; of set_mouse_button, each button before a
        /// frame gets it.
        int (*set_model_ready)(void (*fn)(uint64_t widget));
        int (*keep_model)(uint64_t widget, int on); ///< may run the OnUpdateModel of the frame
        int (*set_mouse_button)(void (*fn)(uint64_t widget, uint32_t button, int down));
        int (*thumb_held)(uint64_t slider);
        int (*declare_script)(const char* kind, const char* name, const char* arguments);
        /// The `count` values on top of the stack are the arguments, taken off it in any case. The script may do anything.
        int (*run_script)(uint64_t widget, const char* name, int count);
        /// The movement or some buttons of the mouse go past the frame: 1, 0 refused, -1 for a tainted script in combat, whose refusal is
        /// told to the interface inside.
        int (*set_mouse)(uint64_t frame, uint32_t flags, uint32_t buttons);
    };

    /// One method of a type of script objects: the client calls fn(state, user) as a function it registered, with
    /// the object as argument 1.
    struct ext_method
    {
        const char* name;
        ext_lua_fn  fn;
        void*       user;
    };

    /// Objects given to the scripts as userdata with methods. A number is never given again. `ended` is called once
    /// per object, when no script holds it and it is not held, and for every object while its script state closes:
    /// possibly from inside any call that allocates in Lua, `create` included, so no function of any table is called
    /// in it.
    struct ext_objects_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint32_t (*add_type)(const char* name, const ext_method* methods, uint32_t count, void (*ended)(uint64_t object));
        uint64_t (*create)(uint32_t type);
        uint64_t (*from_script)(void* state, int index, uint32_t type);
        int (*push)(void* state, uint64_t object);
        int (*alive)(uint64_t object);
        int (*hold)(uint64_t object);
        void (*release)(uint64_t object);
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
        // These three came after the others: a table of 56 bytes ends before them.
        int (*load_files)(const char* const* files, uint32_t count, const char* addon, uint32_t* failed);
        int (*set_login_tooltip)(int on);
        int (*set_login_closing)(void (*fn)(void));
    };

    /// An element of an interface file, named by its address: good during the call that gave it and never after.
    struct ext_xml_node;

    /// The interface files while the client loads them. The functions given to set_element and set_done run as the
    /// client's own code, the taint of an addon set aside and the collector stopped, and must return. Those given to
    /// set_parsed and set_source run the same way, and a script error that leaves one is a line in the client's log.
    struct ext_xml_api
    {
        uint32_t struct_size;
        uint32_t version;
        /* Told of each file once parsed: the only call in which its tree may be changed. */
        void (*set_parsed)(void (*fn)(const char* file, ext_xml_node* root));
        /* Told of each level loaded into a frame, a region, an animation group or an animation, and once the object is
           whole. A moment that is not known is to be ignored. */
        void (*set_element)(void (*fn)(uint32_t moment, uint64_t widget, const ext_xml_node* node));
        /* Told of each script file once read. Nonzero: `other` is the text to run in its place, copied then. */
        void (*set_source)(int (*fn)(const char* file, const char* text, size_t size, const char** other, size_t* other_size));
        const char* (*name)(const ext_xml_node* node);
        const char* (*text)(const ext_xml_node* node);
        const char* (*attribute)(const ext_xml_node* node, const char* key);
        int (*attribute_at)(const ext_xml_node* node, uint32_t index, const char** key, const char** value);
        ext_xml_node* (*parent)(const ext_xml_node* node);
        ext_xml_node* (*first_child)(const ext_xml_node* node);
        ext_xml_node* (*next)(const ext_xml_node* node);
        /* The changes, in the call of set_parsed that runs: 0 or null for any other element. */
        int (*set_name)(ext_xml_node* node, const char* name);
        int (*set_text)(ext_xml_node* node, const char* text);
        int (*set_attribute)(ext_xml_node* node, const char* key, const char* value);
        ext_xml_node* (*add)(ext_xml_node* parent, ext_xml_node* before, const char* name);
        ext_xml_node* (*copy)(const ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before);
        int (*move)(ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before);
        int (*remove)(ext_xml_node* node);
        int (*load_template)(uint64_t widget, const char* name);
        /* These three came after the others: a table of 152 bytes ends before them. */
        uint64_t (*level_taint)(uint64_t widget);
        int (*run_with)(uint64_t taint, void (*fn)(void* data), void* data);
        void (*set_done)(void (*fn)(uint64_t widget, int complete));
        /* The moments this client tells, a bit (1 << moment) for each. A table of 176 bytes ends before it. */
        uint32_t moments;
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

    /// `set_provider` came after the others: a table of 32 bytes ends before it. So did `list`: one of 40 bytes ends before it; and
    /// `number`, one of 48. A client whose table has `number` takes digits alone for the file of that number wherever a path is taken.
    struct ext_files_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*read)(const char* name, uint32_t flags, uint32_t max_size,
                    void (*write)(void* user, const void* bytes, uint32_t size), void* user);
        int (*exists)(const char* name, uint32_t flags);
        void (*set_resolver)(ext_file_resolver fn);
        void (*set_provider)(ext_file_provider fn);
        int (*list)(const char* folder, void (*fn)(void* user, const char* name, int is_folder), void* user);
        uint32_t (*number)(const char* name);
    };

    /// What `open` of "progress" shows. The texts are UTF-8, copied during the call, 8192 bytes of each at most;
    /// a null title or label gets the client's own, a null message shows nothing.
    struct ext_progress_desc
    {
        uint32_t    struct_size;
        uint32_t    flags;
        const char* title;
        const char* message;
        const char* cancel_label;
        uint32_t    total;
    };

    /// A window of the client that shows how far a job is, on a thread of its own. A handle is never given again,
    /// 0 is none. Every function is for any thread, two at once, from ext_host_start on; `open` and `close` wait
    /// for the window's thread.
    struct ext_progress_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint64_t (*open)(const ext_progress_desc* desc);
        int (*update)(uint64_t handle, uint32_t current, uint32_t total, const char* message);
        int (*is_cancelled)(uint64_t handle);
        int (*close)(uint64_t handle);
    };

    /// One entry of a character's list, and one of its whole look: `option` 0 stands for the choice's own.
    struct ext_look_choice
    {
        uint32_t option;
        uint32_t choice;
    };

    /// Where a subject is. Without a character of it (`drawn` 0) all but `revision` is 0, the count of its list too.
    struct ext_look_state
    {
        uint32_t revision;
        uint32_t shown_revision; ///< 0 for a character of a 3.3.5 model, and until a new one shows its first look
        uint32_t drawn;
        uint32_t newer; ///< it is drawn with one of the newer models, which alone take a list
        uint32_t model;
        uint32_t race, sex, class_id;
        uint32_t set_count;
        uint32_t kept_count;
    };

    /// The lists of choices of the players' newer models, by subject: a player's GUID, or 0 for the creation screen.
    struct ext_looks_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint32_t (*set)(uint64_t subject, const ext_look_choice* choices, uint32_t count);
        uint32_t (*clear)(uint64_t subject);
        int (*state)(uint64_t subject, ext_look_state* out, uint32_t size);
        uint32_t (*list)(uint64_t subject, ext_look_choice* out, uint32_t* fates, uint32_t capacity);
        uint32_t (*shown)(uint64_t subject, ext_look_choice* out, uint32_t capacity);
        void (*set_shown)(void (*fn)(uint64_t subject, uint32_t revision));
    };

    /// What `find` of "rows" tells of a table.
    struct ext_rows_table
    {
        uint32_t struct_size; ///< set before the call
        uint32_t rows;
        uint32_t columns;  ///< of the 3.3.5 file, a localised text counted as its 17
        int32_t  least_id; ///< both 0 without rows
        int32_t  most_id;
        int32_t  newer; ///< 1 when the client also took rows of a .db2 file of this name, which are not here
    };

    /// A spell given whole to "rows", and one effect of it: the members of WXL_GivenSpell and WXL_GivenSpellEffect, which say what each
    /// means. Declared as a whole for the SDK's to be held against them; no member is read here.
    struct ext_spell_effect
    {
        uint32_t struct_size, index, has;
        int32_t  effect, aura, base_points, die_sides;
        float    points_per_level, points_per_combo, bonus_coefficient;
        int32_t  target_a, target_b;
        float    radius, radius_per_level, radius_most;
        int32_t  chain_targets;
        float    chain_amplitude;
        int32_t  aura_period;
        float    amplitude;
        int32_t  mechanic, misc_value, misc_value_b, item, trigger_spell;
        uint32_t class_mask[4];
    };
    struct ext_spell
    {
        uint32_t struct_size;
        int32_t  id;
        const char* name;
        const char* subtext;
        const char* description;
        const char* aura_description;
        const ext_spell_effect* effects;
        uint32_t effect_count, has, school_mask;
        int32_t  category, dispel_type, mechanic, defense_type, prevention_type;
        uint32_t attributes[8];
        int32_t  class_set;
        uint32_t class_mask[4];
        int32_t  difficulty, cast_time, cast_time_per_level, cast_time_least, duration;
        int32_t  duration_per_level, duration_most, recovery_time, category_recovery_time, start_recovery_category;
        int32_t  start_recovery_time;
        float    range_least, range_most, range_least_friend, range_most_friend;
        uint32_t range_flags;
        float    speed;
        int32_t  missile, power_type, power_cost, power_cost_per_level;
        float    power_cost_percent;
        int32_t  power_per_second, power_per_second_per_level, rune_cost, power_display, base_level;
        int32_t  spell_level, max_level, max_target_level;
        uint32_t interrupt_flags, aura_interrupt_flags, channel_interrupt_flags, proc_flags;
        int32_t  proc_chance, proc_charges, stacks;
        uint32_t shapeshift_mask[2], shapeshift_exclude[2];
        int32_t  caster_aura_state, caster_aura_state_exclude, caster_aura_spell, caster_aura_spell_exclude;
        uint32_t facing_flags;
        int32_t  spell_focus, areas, min_faction, min_reputation, required_aura_vision;
        uint32_t target_flags, target_creature_types;
        int32_t  target_aura_state, target_aura_state_exclude, target_aura_spell, target_aura_spell_exclude, max_targets;
        int32_t  totem[2], totem_category[2], reagent[8], reagent_count[8], equipped_item_class;
        int32_t  equipped_item_subclasses, equipped_item_slots, visual[2], icon;
        uint32_t icon_file;
        int32_t  active_icon;
        uint32_t active_icon_file;
        int32_t  priority, stance_bar_order, modal_next_spell, description_variables;
    };

    /// The 3.3.5 tables of the game as the client holds them, read only: a row by its place in the file, a column by its
    /// number there. Every function is for any thread, without a lock, but the last three. `find` answers null until the client has read
    /// its tables, before its login screen; from then on a table, a place and a text hold until the client closes.
    struct ext_rows_api
    {
        uint32_t struct_size;
        uint32_t version;
        const void* (*find)(const char* name, ext_rows_table* out);
        uint32_t (*place)(const void* table, int32_t id);
        int (*id)(const void* table, uint32_t place, int32_t* out);
        int (*number)(const void* table, uint32_t place, uint32_t column, uint32_t* out);
        const char* (*text)(const void* table, uint32_t place, uint32_t column);
        // These came after the others: a table of 48 bytes ends before them. Main thread.
        void* use_newer; ///< not called here
        /// `fn` is called once, when the client has read its tables; null takes it back. 0 once it has begun to read them.
        int (*set_giver)(void (*fn)(void));
        /// From inside `fn` only: how many were taken. They are copied.
        uint32_t (*give_spells)(const ext_spell* spells, uint32_t count);
    };

    /// What a texture shows of its file, for "drawing".
    struct ext_drawing_picture
    {
        uint32_t struct_size;
        uint32_t flags;
        float left, top, right, bottom;                             ///< 0 to 1
        float margin_left, margin_top, margin_right, margin_bottom; ///< in pixels of the file
        float    scale;                                             ///< units of the interface for one of them
        uint32_t zero;
    };

    struct ext_drawing_mask
    {
        uint64_t texture;
        uint32_t outside_x;
        uint32_t outside_y;
    };

    /// How a texture is drawn: grey, sharp pixels, a sweep in turns, soft edges in units of the interface.
    struct ext_drawing_effect
    {
        uint32_t struct_size;
        uint32_t flags;
        float    grey, sharp;
        float    angle_from, angle_to, angle_soft;
        uint32_t zero;
        float    soft_left, soft_top, soft_right, soft_bottom;
    };

    /// What an animation does in place of what its class does.
    struct ext_drawing_animation
    {
        uint32_t struct_size;
        uint32_t property;           ///< kAnimate*
        uint64_t target;             ///< 0: what its group is on
        float    from[4], to[4];
        float    origin_x, origin_y; ///< in the rectangle of the target, for a scale and a turn
        uint32_t flags;
        uint32_t columns, rows, frames; ///< of a sheet
    };

    /// How a text is laid out.
    struct ext_drawing_text
    {
        uint32_t struct_size;
        uint32_t max_lines;   ///< 0: no limit
        float    scale;       ///< times the height of the font
        int32_t  fade_start;  ///< in letters; -1: no fade
        int32_t  fade_length;
        uint32_t flags;       ///< 0
    };

    /// What the client draws for the interface beside its own methods, on the frames and the regions of "widgets". Every
    /// function that sets answers 1 done, 0 refused, or -1: a protected frame in combat, with an addon's taint in place. The
    /// table grows at its end, by groups of functions that come whole.
    /// It copies the structs and keeps no pointer of the core. A blocked set_clip, set_level, set_look or set_scale tells the interface
    /// before it returns, and a handler of a script can come back in here meanwhile.
    /// Every client with this table has the held bit (kDrawingHeld) and the keep flag (kLevelKeep): the core counts on both.
    struct ext_drawing_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint32_t (*can)(void); ///< bits, none for the functions below
        int (*set_clip)(uint64_t frame, uint32_t flags);
        int (*set_level)(uint64_t frame, int32_t level, uint32_t flags);
        int (*set_sub_level)(uint64_t region, int32_t sub_level);
        // A client may end before these.
        int (*set_picture)(uint64_t texture, const ext_drawing_picture* picture);
        int (*set_turn)(uint64_t texture, float turns, float origin_x, float origin_y);
        // Or before these.
        int (*set_masks)(uint64_t texture, const ext_drawing_mask* masks, uint32_t count);
        int (*set_effect)(uint64_t texture, const ext_drawing_effect* effect);
        int (*set_own_drawing)(uint64_t frame, int on); ///< a cooldown or a status bar; 1 the stock state
        // Or before these.
        int (*set_animation)(uint64_t animation, const ext_drawing_animation* change);
        int (*set_group_end)(uint64_t group, uint32_t flags);
        // Or before any of these, each by itself.
        int (*set_text)(uint64_t string, const ext_drawing_text* text);
        int (*set_look)(uint64_t widget, uint32_t flags); ///< all of them at once
        int (*set_scale)(uint64_t region, float scale);
        // With it came kAnimationHoldStart, which a client that ends before it refuses.
        int (*play_from)(uint64_t group, float seconds); ///< runs scripts, as Play; 1 or 0
        int (*set_corners)(uint64_t texture, const float* offsets); ///< eight, copied; null for none. 1 or 0
    };
    /// One character of a list, and a list, as "characters" tells them; valid during the call only. The step from one character to
    /// the next is `character_size`.
    struct ext_character
    {
        uint32_t    struct_size;
        uint32_t    map;
        uint64_t    guid;
        const char* name;
        uint32_t    zone;
        uint32_t    guild;
        uint32_t    flags;
        uint32_t    customize;
        uint8_t     race, class_id, sex, level;
        uint8_t     first_login;
        uint8_t     look[5];
        uint8_t     reserved[6];
    };

    struct ext_character_list
    {
        uint32_t             struct_size;
        uint32_t             state;
        const ext_character* characters; ///< null when the state has none
        uint32_t             count;
        uint32_t             character_size;
        int32_t              code;
        uint32_t             region, battlegroup, realm;
        const char*          account;
    };

    /// How a request of the character screens ended.
    struct ext_character_answer
    {
        uint32_t    struct_size;
        uint32_t    what;
        uint64_t    guid;
        const char* token;
        int32_t     code;
        uint32_t    result;
    };

    /// The character screens. Every function that sets answers 1, or 0 with nothing changed. The two that are told run as the client's
    /// own code and must return; what the first one causes is told inside it, eight deep at most. While the second is set no request
    /// of those screens is made inside it.
    struct ext_characters_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*set_list)(void (*fn)(const ext_character_list* list));
        int (*set_order)(const uint64_t* guids, uint32_t count);
        int (*set_limit)(uint32_t most);
        int (*set_answer)(int (*fn)(const ext_character_answer* answer));
        int (*set_creation_look)(const uint8_t* look, uint32_t mask);
        int (*check_name)(const char* name, uint32_t* code, const char** token);
        /* This one came after the others: a table of 56 bytes ends before it. Scripts and the two functions above run inside it. */
        int (*end_connection)(void);
    };
    /// Settings saved with the client's own: declared by a name, a default and a scope, 1 for done. The function is told each change
    /// of a declared one after the value is written, as the client's own code.
    struct ext_variables_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*declare)(const char* name, const char* value, uint32_t scope);
        uint32_t (*get)(const char* name, char* out, uint32_t size);
        int (*set)(const char* name, const char* value);
        int (*set_changed)(void (*fn)(const char* name, const char* value, uint32_t why));
        /* This one came after the others: a table of 40 bytes ends before it. Told of every setting, at the next frame. */
        int (*set_any_changed)(void (*fn)(const char* name, const char* value));
    };
    /// Spells: the text of one, the tools the player holds, the spells that replace others, the attack that goes on by itself. Every
    /// function that sets answers 1, or 0 with nothing changed; scripts may run inside those of the tools and the replacements.
    struct ext_spells_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint32_t (*description)(uint32_t spell, char* out, uint32_t size);
        int (*set_held_tools)(const uint32_t* categories, uint32_t count);
        int (*set_replacements)(int on);
        uint32_t (*replacement)(uint32_t spell);
        int (*set_replacements_changed)(void (*fn)(void));
        int (*set_attack_policy)(uint32_t flags);
    };
    /// Items: the answers of the server about them, the numbers of those kept while the client runs only, a line under a name. Each
    /// answers 1, or 0 with nothing changed. While the function of the line runs every table of the main thread refuses.
    struct ext_items_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*set_answer)(int (*fn)(uint32_t id, uint32_t what, uint32_t flags, const uint8_t* tail, uint32_t size));
        int (*set_volatile)(uint32_t first, uint32_t last);
        int (*set_name_line)(int (*fn)(uint32_t id, char* text, uint32_t size, uint32_t* argb));
    };
    /// Sounds started and held by a number, with no place in the world. The volume and the settings of the player stay above them.
    struct ext_sound
    {
        uint32_t    struct_size;
        uint32_t    file_id; ///< for a null file
        const char* file;
        uint32_t    channel, flags;
        float       volume, fade_in;
    };
    struct ext_sound_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*play)(const ext_sound* what, uint64_t* sound);
        int (*stop)(uint64_t sound, float fade);
        int (*playing)(uint64_t sound);
        int (*set_volume)(uint64_t sound, float volume);
        /// fn is told each that is over, once, at the start of a frame and never inside a call of this table.
        int (*set_ended)(void (*fn)(uint64_t sound));
    };
    /// Addons the client does not list, and that a DLL answers for. Each function may be null; a name is good during the call only. They
    /// run as the client's own code, and must return.
    struct ext_addon_source
    {
        uint32_t struct_size;
        uint32_t reserved;
        int (*owns)(const char* name);  ///< 1: left out of the list of the client. Asked as it is made, at each accepted login
        /// 0 unknown, 1 not loaded, 2 loading, 3 loaded. While `load` runs for the name it is loading until this answers 3, and this is
        /// not called again for a name it asks the client about by itself; a client of before does not ask while `load` runs, and calls
        /// again.
        int (*state)(const char* name);
        int (*loadable)(const char* name, int demand_load, uint32_t* reason, uint32_t* dependency_reason);
        /// load_files is taken directly inside it, whoever asks, and neither in as_own or protect nor in what a script calls.
        int (*load)(const char* name);
        const char* (*metadata)(const char* name, const char* key);
    };
    struct ext_addons_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*set_source)(const ext_addon_source* source); ///< copied; null: none
    };

    /// What `describe` of "hooks" says of a function of the client. The texts stay good until the client ends.
    struct ext_hook_function
    {
        uint64_t    signature, layout;
        const char* name;
        const char* text;
        const char* file;
        uint32_t    line;
        uint32_t    flags;
        uint32_t    state; ///< of client::hooks, kCan or why not
        uint32_t    hooks;
        void (*code)(void); ///< the entry, its hooks met; null unless `state` is kCan
    };

    /// Functions of a DLL in the place of those of the client, by name. The client keeps `mine` and the place of `next` as long as the hook
    /// is on. At its closing it looks into the modules the hooks came from, whether or not they are still loaded: `mine` must not be in a
    /// DLL that was freed by then.
    struct ext_hooks_api
    {
        uint32_t struct_size;
        uint32_t version;
        uint32_t (*find)(const char* name, uint64_t signature);
        int (*describe)(const char* name, uint32_t which, ext_hook_function* out);
        uint32_t (*attach)(const char* who, const char* name, uint64_t signature, int32_t order, void (*mine)(void), void (**next)(void),
                           uint32_t* hook);
        int (*detach)(uint32_t hook); ///< 0: the hook is still on
    };
    /// Stages: models a DLL puts together in one frame of the type Model, seen by one camera. A number is never given again. Each answers
    /// 1, or 0 with nothing changed; the four that read write nothing then.
    struct ext_stage_camera
    {
        uint32_t struct_size;
        float    x, y, z;
        float    target_x, target_y, target_z;
        float    roll;
        float    field_of_view; ///< of the diagonal
        float    near_clip, far_clip;
    };
    struct ext_stage_model
    {
        uint32_t                struct_size;
        uint32_t                file_id;
        const char*             file;   ///< under 260 bytes
        const ext_model_outfit* outfit; ///< for this display
        uint32_t                display;
        uint32_t                reserved;
    };
    struct ext_stage_place
    {
        uint32_t struct_size;
        uint32_t flags;  ///< 1: hidden
        uint64_t parent; ///< a model of the same stage; 0 for the stage
        uint32_t point;
        float    x, y, z;
        float    yaw, pitch, roll;
        float    scale;
        float    alpha;
        uint32_t reserved;
    };
    struct ext_stage_animation
    {
        uint32_t struct_size;
        int32_t  animation, variation, key_bone;
        uint32_t start; ///< in ms
        float    speed;
        uint32_t flags; ///< 1: blended; 2: once
    };
    struct ext_stage_point
    {
        uint32_t struct_size;
        float    x, y, z;
        float    forward_x, forward_y, forward_z;
        float    up_x, up_y, up_z;
        float    scale; ///< the whole size there, times that of a file; not written by a client of before, whose form ends here at 40 bytes
    };
    struct ext_stage_weapon
    {
        uint32_t display; ///< of ItemDisplayInfo, the newer tables first; 0, or one no table has: an empty hand
        uint32_t inventory_type;
    };
    struct ext_stage_clothes
    {
        uint32_t         struct_size;
        uint32_t         items[11];  ///< as in ext_model_outfit
        ext_stage_weapon weapons[3]; ///< main hand, off hand, ranged
    };
    struct ext_stages_api
    {
        uint32_t struct_size;
        uint32_t version;
        /// A stage ends with `close`, its frame, the interface and this DLL. That of the screen where a character is made: as soon as the
        /// screen is left.
        int (*open)(uint64_t frame, uint64_t* stage);
        int (*close)(uint64_t stage);
        int (*set_camera)(uint64_t stage, const ext_stage_camera* camera);
        int (*add)(uint64_t stage, const ext_stage_model* what, uint64_t* model);
        int (*place)(uint64_t model, const ext_stage_place* place);
        int (*animate)(uint64_t model, const ext_stage_animation* what);
        /// With all that stands on it, whose numbers end here. `flags` 1: they are seen, and counted, until their particles are gone, 30
        /// seconds at most.
        int (*remove)(uint64_t model, uint32_t flags);
        /// fn is told what becomes of the models, at the start of a frame and never inside a call of this table.
        int (*set_told)(void (*fn)(uint64_t model, uint32_t what, int32_t key_bone));
        int (*camera)(uint64_t model, uint32_t index, ext_stage_camera* out);
        int (*point)(uint64_t model, uint32_t attachment, ext_stage_point* out);
        int (*sequence)(uint64_t model, uint32_t animation, int32_t variation, uint32_t* ms);
        int (*has_bone)(uint64_t model, uint32_t key_bone);
        // ---- a client of before ends here ----
        /// 1: the background, 2: the character of the screen where one is made. The same number each time, told ready again whenever the
        /// client made it again; not counted.
        int (*client_model)(uint64_t stage, uint32_t which, uint64_t* model);
        int (*wear)(uint64_t model, const ext_stage_clothes* clothes); ///< null: its own
        // ---- a client of before ends here ----
        /// Blurs these models of the stage behind the others, in place of the last ones: `strength` in parts of the height of the frame.
        /// None, or 0: no blur.
        int (*set_blur)(uint64_t stage, const uint64_t* behind, uint32_t count, float strength);
    };
    /// Amounts: the shown numbers, multiplied by a factor for each kind, and what a text of an enchantment or of a spell is made of. Each
    /// answers 1, or 0 with nothing changed. While one of the two functions runs every table of the main thread refuses.
    struct ext_amount_factors
    {
        uint32_t      struct_size;
        uint32_t      flags;
        const double* factors;
        uint32_t      count;
        const char*   thousands;
        const char*   decimal;
    };
    struct ext_effect_points
    {
        uint32_t struct_size;
        uint32_t spell;
        uint32_t stage;
        uint32_t effect;
        uint32_t effects;
        uint32_t stacks;
        uint32_t pet;
        uint32_t slot;
        uint64_t unit;
        float    lowest;
        float    highest;
    };
    struct ext_amounts_api
    {
        uint32_t struct_size;
        uint32_t version;
        int (*set_factors)(const ext_amount_factors* factors);
        int (*set_enchantment_text)(int (*fn)(uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size));
        int (*set_effect_points)(int (*fn)(ext_effect_points* points));
    };
}

static_assert(sizeof(void*) == 8, "the tables are a 64-bit client's");
static_assert(sizeof(ext_character) == 56 && offsetof(ext_character, name) == 16 && offsetof(ext_character, race) == 40 &&
              offsetof(ext_character, look) == 45);
static_assert(sizeof(ext_character_list) == 48 && offsetof(ext_character_list, characters) == 8 && offsetof(ext_character_list, code) == 24 &&
              offsetof(ext_character_list, account) == 40);
static_assert(sizeof(ext_character_answer) == 32 && offsetof(ext_character_answer, token) == 16 && offsetof(ext_character_answer, result) == 28);
static_assert(sizeof(ext_characters_api) == 64 && offsetof(ext_characters_api, set_list) == 8 && offsetof(ext_characters_api, set_order) == 16 &&
              offsetof(ext_characters_api, set_limit) == 24 && offsetof(ext_characters_api, set_answer) == 32 &&
              offsetof(ext_characters_api, set_creation_look) == 40 && offsetof(ext_characters_api, check_name) == 48 &&
              offsetof(ext_characters_api, end_connection) == 56);
static_assert(sizeof(ext_variables_api) == 48 && offsetof(ext_variables_api, declare) == 8 && offsetof(ext_variables_api, get) == 16 &&
              offsetof(ext_variables_api, set) == 24 && offsetof(ext_variables_api, set_changed) == 32 &&
              offsetof(ext_variables_api, set_any_changed) == 40);
static_assert(sizeof(ext_host_api) == 88 && offsetof(ext_host_api, language) == 80);
static_assert(sizeof(ext_life) == 40 && offsetof(ext_life, entities) == 16);
static_assert(sizeof(ext_api) == 184 && offsetof(ext_api, on_life) == 48 && offsetof(ext_api, self) == 64 &&
              offsetof(ext_api, log) == 160);
static_assert(sizeof(ext_lua_api) == 224 && offsetof(ext_lua_api, as_own) == 168 &&
              offsetof(ext_lua_api, keep_function) == 176 && offsetof(ext_lua_api, is_function) == 200 &&
              offsetof(ext_lua_api, forward_function) == 208 && offsetof(ext_lua_api, get_global) == 216);
static_assert(sizeof(ext_widgets_api) == 216 && offsetof(ext_widgets_api, from_script) == 8 &&
              offsetof(ext_widgets_api, mouse_focus) == 104 && offsetof(ext_widgets_api, tooltip_line) == 112 &&
              offsetof(ext_widgets_api, set_tooltip_sized) == 120 && offsetof(ext_widgets_api, set_ended) == 128 &&
              offsetof(ext_widgets_api, set_model_display) == 136 && offsetof(ext_widgets_api, set_model_outfit) == 144 &&
              offsetof(ext_widgets_api, set_model_animation) == 152 && offsetof(ext_widgets_api, set_model_ready) == 160 &&
              offsetof(ext_widgets_api, keep_model) == 168 && offsetof(ext_widgets_api, set_mouse_button) == 176 &&
              offsetof(ext_widgets_api, thumb_held) == 184 && offsetof(ext_widgets_api, declare_script) == 192 &&
              offsetof(ext_widgets_api, run_script) == 200 && offsetof(ext_widgets_api, set_mouse) == 208);
static_assert(sizeof(ext_model_outfit) == 84 && offsetof(ext_model_outfit, display) == 4 && offsetof(ext_model_outfit, skin) == 20 &&
              offsetof(ext_model_outfit, items) == 40);
static_assert(sizeof(ext_spells_api) == 56 && offsetof(ext_spells_api, description) == 8 && offsetof(ext_spells_api, set_held_tools) == 16 &&
              offsetof(ext_spells_api, set_replacements) == 24 && offsetof(ext_spells_api, replacement) == 32 &&
              offsetof(ext_spells_api, set_replacements_changed) == 40 && offsetof(ext_spells_api, set_attack_policy) == 48);
static_assert(sizeof(ext_items_api) == 32 && offsetof(ext_items_api, set_answer) == 8 && offsetof(ext_items_api, set_volatile) == 16 &&
              offsetof(ext_items_api, set_name_line) == 24);
static_assert(sizeof(ext_sound) == 32 && offsetof(ext_sound, file) == 8 && offsetof(ext_sound, channel) == 16 &&
              offsetof(ext_sound, volume) == 24);
static_assert(sizeof(ext_sound_api) == 48 && offsetof(ext_sound_api, play) == 8 && offsetof(ext_sound_api, stop) == 16 &&
              offsetof(ext_sound_api, playing) == 24 && offsetof(ext_sound_api, set_volume) == 32 &&
              offsetof(ext_sound_api, set_ended) == 40);
static_assert(sizeof(ext_addon_source) == 48 && offsetof(ext_addon_source, owns) == 8 && offsetof(ext_addon_source, state) == 16 &&
              offsetof(ext_addon_source, loadable) == 24 && offsetof(ext_addon_source, load) == 32 &&
              offsetof(ext_addon_source, metadata) == 40);
static_assert(sizeof(ext_addons_api) == 16 && offsetof(ext_addons_api, set_source) == 8);
static_assert(sizeof(ext_hook_function) == 64 && offsetof(ext_hook_function, name) == 16 && offsetof(ext_hook_function, line) == 40 &&
              offsetof(ext_hook_function, state) == 48 && offsetof(ext_hook_function, code) == 56);
static_assert(sizeof(ext_hooks_api) == 40 && offsetof(ext_hooks_api, find) == 8 && offsetof(ext_hooks_api, describe) == 16 &&
              offsetof(ext_hooks_api, attach) == 24 && offsetof(ext_hooks_api, detach) == 32);
static_assert(sizeof(ext_stage_camera) == 44 && offsetof(ext_stage_camera, target_x) == 16 && offsetof(ext_stage_camera, roll) == 28 &&
              offsetof(ext_stage_camera, far_clip) == 40);
static_assert(sizeof(ext_stage_model) == 32 && offsetof(ext_stage_model, file) == 8 && offsetof(ext_stage_model, outfit) == 16 &&
              offsetof(ext_stage_model, display) == 24);
static_assert(sizeof(ext_stage_place) == 56 && offsetof(ext_stage_place, parent) == 8 && offsetof(ext_stage_place, point) == 16 &&
              offsetof(ext_stage_place, x) == 20 && offsetof(ext_stage_place, scale) == 44 && offsetof(ext_stage_place, reserved) == 52);
static_assert(sizeof(ext_stage_animation) == 28 && offsetof(ext_stage_animation, key_bone) == 12 &&
              offsetof(ext_stage_animation, flags) == 24);
static_assert(sizeof(ext_stage_point) == 44 && offsetof(ext_stage_point, forward_x) == 16 && offsetof(ext_stage_point, up_x) == 28 &&
              offsetof(ext_stage_point, scale) == 40);
static_assert(sizeof(ext_stage_weapon) == 8 && sizeof(ext_stage_clothes) == 72 && offsetof(ext_stage_clothes, items) == 4 &&
              offsetof(ext_stage_clothes, weapons) == 48);
static_assert(offsetof(ext_stages_api, client_model) == 104 && offsetof(ext_stages_api, wear) == 112 &&
              offsetof(ext_stages_api, set_blur) == 120);
static_assert(sizeof(ext_stages_api) == 128 && offsetof(ext_stages_api, open) == 8 && offsetof(ext_stages_api, close) == 16 &&
              offsetof(ext_stages_api, set_camera) == 24 && offsetof(ext_stages_api, add) == 32 && offsetof(ext_stages_api, place) == 40 &&
              offsetof(ext_stages_api, animate) == 48 && offsetof(ext_stages_api, remove) == 56 &&
              offsetof(ext_stages_api, set_told) == 64 && offsetof(ext_stages_api, camera) == 72 && offsetof(ext_stages_api, point) == 80 &&
              offsetof(ext_stages_api, sequence) == 88 && offsetof(ext_stages_api, has_bone) == 96);
static_assert(sizeof(ext_amounts_api) == 32 && offsetof(ext_amounts_api, set_factors) == 8 &&
              offsetof(ext_amounts_api, set_enchantment_text) == 16 && offsetof(ext_amounts_api, set_effect_points) == 24);
static_assert(sizeof(ext_amount_factors) == 40 && offsetof(ext_amount_factors, factors) == 8 && offsetof(ext_amount_factors, count) == 16 &&
              offsetof(ext_amount_factors, thousands) == 24 && offsetof(ext_amount_factors, decimal) == 32);
static_assert(sizeof(ext_effect_points) == 48 && offsetof(ext_effect_points, slot) == 28 && offsetof(ext_effect_points, unit) == 32 &&
              offsetof(ext_effect_points, lowest) == 40 && offsetof(ext_effect_points, highest) == 44);
static_assert(sizeof(ext_objects_api) == 64 && offsetof(ext_objects_api, add_type) == 8 && sizeof(ext_method) == 24);
static_assert(sizeof(ext_interface_api) == 80 && offsetof(ext_interface_api, execute) == 48 && offsetof(ext_interface_api, load_files) == 56 &&
              offsetof(ext_interface_api, set_login_tooltip) == 64 && offsetof(ext_interface_api, set_login_closing) == 72);
static_assert(sizeof(ext_xml_api) == 184 && offsetof(ext_xml_api, set_element) == 16 && offsetof(ext_xml_api, name) == 32 &&
              offsetof(ext_xml_api, next) == 80 && offsetof(ext_xml_api, load_template) == 144 &&
              offsetof(ext_xml_api, level_taint) == 152 && offsetof(ext_xml_api, run_with) == 160 &&
              offsetof(ext_xml_api, set_done) == 168 && offsetof(ext_xml_api, moments) == 176);
static_assert(sizeof(ext_net_api) == 48);
static_assert(sizeof(ext_files_api) == 56 && offsetof(ext_files_api, set_resolver) == 24 &&
              offsetof(ext_files_api, set_provider) == 32 && offsetof(ext_files_api, list) == 40 && offsetof(ext_files_api, number) == 48);
static_assert(sizeof(ext_progress_desc) == 40 && offsetof(ext_progress_desc, total) == 32);
static_assert(sizeof(ext_progress_api) == 40 && offsetof(ext_progress_api, close) == 32);
static_assert(sizeof(ext_look_choice) == 8 && offsetof(ext_look_choice, choice) == 4);
static_assert(sizeof(ext_look_state) == 40 && offsetof(ext_look_state, newer) == 12 &&
              offsetof(ext_look_state, class_id) == 28 && offsetof(ext_look_state, kept_count) == 36);
static_assert(sizeof(ext_looks_api) == 56 && offsetof(ext_looks_api, set) == 8 && offsetof(ext_looks_api, state) == 24 &&
              offsetof(ext_looks_api, shown) == 40 && offsetof(ext_looks_api, set_shown) == 48);
static_assert(sizeof(ext_rows_table) == 24 && offsetof(ext_rows_table, least_id) == 12 && offsetof(ext_rows_table, newer) == 20);
static_assert(sizeof(ext_rows_api) == 72 && offsetof(ext_rows_api, find) == 8 && offsetof(ext_rows_api, number) == 32 &&
              offsetof(ext_rows_api, text) == 40 && offsetof(ext_rows_api, set_giver) == 56 && offsetof(ext_rows_api, give_spells) == 64);
static_assert(sizeof(ext_spell_effect) == 112 && offsetof(ext_spell_effect, target_a) == 40 && offsetof(ext_spell_effect, class_mask) == 96);
static_assert(sizeof(ext_spell) == 496 && offsetof(ext_spell, effects) == 40 && offsetof(ext_spell, power_cost_percent) == 216 &&
              offsetof(ext_spell, description_variables) == 492);
static_assert(sizeof(ext_drawing_api) == 136 && offsetof(ext_drawing_api, can) == 8 && offsetof(ext_drawing_api, set_clip) == 16 &&
              offsetof(ext_drawing_api, set_level) == 24 && offsetof(ext_drawing_api, set_sub_level) == 32 &&
              offsetof(ext_drawing_api, set_picture) == 40 && offsetof(ext_drawing_api, set_turn) == 48 &&
              offsetof(ext_drawing_api, set_masks) == 56 && offsetof(ext_drawing_api, set_effect) == 64 &&
              offsetof(ext_drawing_api, set_own_drawing) == 72 && offsetof(ext_drawing_api, set_animation) == 80 &&
              offsetof(ext_drawing_api, set_group_end) == 88 && offsetof(ext_drawing_api, set_text) == 96 &&
              offsetof(ext_drawing_api, set_look) == 104 && offsetof(ext_drawing_api, set_scale) == 112 &&
              offsetof(ext_drawing_api, play_from) == 120 && offsetof(ext_drawing_api, set_corners) == 128);
static_assert(sizeof(ext_drawing_text) == 24 && offsetof(ext_drawing_text, max_lines) == 4 && offsetof(ext_drawing_text, scale) == 8 &&
              offsetof(ext_drawing_text, fade_start) == 12 && offsetof(ext_drawing_text, fade_length) == 16);
static_assert(sizeof(ext_drawing_animation) == 72 && offsetof(ext_drawing_animation, target) == 8 &&
              offsetof(ext_drawing_animation, from) == 16 && offsetof(ext_drawing_animation, to) == 32 &&
              offsetof(ext_drawing_animation, origin_x) == 48 && offsetof(ext_drawing_animation, flags) == 56 &&
              offsetof(ext_drawing_animation, columns) == 60 && offsetof(ext_drawing_animation, frames) == 68);
static_assert(sizeof(ext_drawing_mask) == 16 && offsetof(ext_drawing_mask, outside_x) == 8 && sizeof(ext_drawing_effect) == 48 &&
              offsetof(ext_drawing_effect, grey) == 8 && offsetof(ext_drawing_effect, angle_from) == 16 &&
              offsetof(ext_drawing_effect, angle_soft) == 24 && offsetof(ext_drawing_effect, soft_left) == 32);
static_assert(sizeof(ext_drawing_picture) == 48 && offsetof(ext_drawing_picture, left) == 8 &&
              offsetof(ext_drawing_picture, margin_left) == 24 && offsetof(ext_drawing_picture, scale) == 40);

namespace wxl::host::client
{
    constexpr uint32_t kAbi = 1;

    /// The version each table is asked for, and carries.
    constexpr uint32_t kLuaVersion = 1, kInterfaceVersion = 2, kNetVersion = 1, kFilesVersion = 2, kWidgetsVersion = 1,
                       kObjectsVersion = 1, kProgressVersion = 1, kXmlVersion = 1, kLooksVersion = 1, kRowsVersion = 1,
                       kDrawingVersion = 1, kCharactersVersion = 1, kVariablesVersion = 1,
                       kSpellsVersion = 1, kItemsVersion = 1, kAmountsVersion = 1, kSoundVersion = 1,
                       kAddonsVersion = 1, kStagesVersion = 1, kHooksVersion = 1;

    /// What "rows" answers for a row there is not.
    constexpr uint32_t kNoRow = 0xFFFFFFFFu;

    /// Flags of ext_progress_desc, and the most bytes the client copies of each of its texts.
    constexpr uint32_t kProgressCancel = 1, kProgressNoTotal = 2;
    constexpr size_t   kProgressText   = 8192;

    /// The longest list of "looks", the subject of its creation screen, and what becomes of an entry of a list.
    constexpr uint32_t kLookChoicesMax = 64;
    constexpr uint64_t kLookCreation   = 0;
    constexpr uint32_t kLookKept = 0, kLookUnknownChoice = 1, kLookOtherModel = 2, kLookOptionMismatch = 3,
                       kLookDuplicateOption = 4, kLookNeedsChoice = 5, kLookNotJudged = 255;

    /// What the functions of "drawing" that set something answer, and their flags.
    constexpr int      kDrawDone = 1, kDrawRefused = 0, kDrawBlocked = -1;
    constexpr uint32_t kClipChildren = 1, kClipOwn = 2, kClipMouse = 4;
    constexpr uint32_t kLevelFixed = 1, kStrataFixed = 2, kLevelKeep = 4;
    constexpr uint32_t kPictureRepeatX = 1, kPictureRepeatY = 2;
    constexpr uint32_t kMasksMost = 3, kMaskOutsideLast = 3;
    constexpr uint32_t kAnimateAlpha = 1, kAnimateScale = 2, kAnimateMove = 3, kAnimateTurn = 4, kAnimateCoordinates = 5,
                       kAnimateFrames = 6, kAnimateAngles = 7, kAnimateColour = 8;
    constexpr uint32_t kAnimationAdd = 1, kAnimationHoldStart = 2, kGroupKeepAlpha = 1, kGroupKeepFrames = 2;
    constexpr uint32_t kLookOwnAlpha = 1, kLookFlat = 2, kLookWholePixels = 4;
    /// The bits of ext_drawing_api::can: the programs of masks and effects, from the files of the player, are there now and stay; a
    /// combat runs.
    constexpr uint32_t kDrawingProgram = 1, kDrawingHeld = 2;

    /// Stages of the client's start and end, told once each; a number not known is ignored.
    constexpr uint32_t kStageArchives = 1; ///< the archives are about to be opened
    constexpr uint32_t kStageEngine   = 2; ///< the engine starts: archives and settings are read, no graphics device yet
    constexpr uint32_t kStageClosing  = 3; ///< the client ends: the device, the interface and the archives still answer

    /// The tables, null for one this client lacks; set by Bind.
    inline const ext_host_api*      g_host      = nullptr;
    inline const ext_lua_api*       g_lua       = nullptr;
    inline const ext_interface_api* g_interface = nullptr;
    inline const ext_net_api*       g_net       = nullptr;
    inline const ext_widgets_api*   g_widgets   = nullptr;
    inline const ext_objects_api*   g_objects   = nullptr;
    inline const ext_xml_api*       g_xml       = nullptr;
    inline const ext_looks_api*     g_looks     = nullptr;
    inline const ext_drawing_api*   g_drawing   = nullptr;
    inline const ext_characters_api* g_characters = nullptr;
    inline const ext_variables_api* g_variables = nullptr;
    inline const ext_spells_api*    g_spells    = nullptr;
    inline const ext_items_api*     g_items     = nullptr;
    inline const ext_sound_api*     g_sound     = nullptr;
    inline const ext_addons_api*    g_addons    = nullptr;
    inline const ext_stages_api*    g_stages    = nullptr;
    inline const ext_hooks_api*     g_hooks     = nullptr;
    inline const ext_amounts_api*   g_amounts   = nullptr;
    /// Read on any thread, written on the main one.
    inline std::atomic<const ext_progress_api*> g_progress{ nullptr };
    inline std::atomic<const ext_rows_api*>     g_rows{ nullptr };
    inline std::atomic<const ext_files_api*>    g_files{ nullptr };

    // Whose fault a fault is. A fault raised while a function of the client runs is the client's, whoever called
    // that function: unwinding the client from the middle of it would leave what it was doing half done. So each
    // function below marks its thread for the time of its call into the client (Into), each function the client
    // calls back takes the mark off for the time it runs (Back), and both put back what they found: the mark says
    // whether the innermost code of this DLL's making on the thread's stack is the client's. The owners' guard asks
    // Faulting at the moment of a fault and lets the client's through; an extension that hands the client an argument
    // it faults on ends the client with it. A script error jumps from inside the client over frames of this DLL
    // without running a destructor: the function that entered the protected call is the one that puts the mark back,
    // when that call returns. A fault the guard catches was raised with the mark off, which is how the guard found it.
    //
    // The guard takes the mark off itself as it enters the code of an extension (Leave), and puts it back once that is over (Return): the
    // client's functions may call one of an extension's that took the place of another (wxl.hooks), which is not told by a call back. So
    // the extension is entered in the middle of the client's code, and what faults in it is its own all the same.
    //
    // Into puts back whose code runs too (owners::Current). The client may end a script error itself, one that jumped over a
    // Call of the owners' guard: whoever called the client goes on as itself all the same.
    inline thread_local bool t_inClient = false;
    /// Whether a function of an extension table ran already when the innermost code of an extension was entered: the client says no more
    /// than that one runs, so nothing is concluded from it then, and a fault in a further one counts as the extension's.
    inline thread_local bool t_wasInTable = false;

    /// Around one call of a function of the client.
    struct Into
    {
        const bool                before = t_inClient;
        const runtime::owners::Id caller = runtime::owners::Current();
        Into() { t_inClient = true; }
        ~Into() { t_inClient = before, runtime::owners::Resume(caller); }
        Into(const Into&)            = delete;
        Into& operator=(const Into&) = delete;
    };

    /// Around the code of this DLL, and of an extension behind it, that the client calls back.
    struct Back
    {
        const bool before = t_inClient;
        Back() { t_inClient = false; }
        ~Back() { t_inClient = before; }
        Back(const Back&)            = delete;
        Back& operator=(const Back&) = delete;
    };

    /// Whether `api` is a table this host can work with: its abi, and long enough to hold `get`.
    /// Taken without its last function too: Language answers null then.
    inline bool Accepts(const ext_host_api* api)
    {
        return api && api->abi == kAbi && api->struct_size >= offsetof(ext_host_api, language);
    }

    /// The language the client has chosen, four letters; null before kStageArchives and on a client that does not tell it. Main thread.
    inline const char* Language()
    {
        return g_host && g_host->struct_size >= sizeof(ext_host_api) && g_host->language ? g_host->language() : nullptr;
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
        // Taken without its last six functions too: lua::HasKept and lua::HasGlobals say which.
        g_lua       = Get<ext_lua_api>("lua", kLuaVersion, offsetof(ext_lua_api, keep_function));
        // Taken without its last functions too: widgets::HasMouse, HasTooltips and HasEnds say so.
        g_widgets   = Get<ext_widgets_api>("widgets", kWidgetsVersion, offsetof(ext_widgets_api, mouse_focus));
        g_objects   = Get<ext_objects_api>("objects", kObjectsVersion);
        // Taken without its last three functions too: ui::HasLogin says so.
        g_interface = Get<ext_interface_api>("interface", kInterfaceVersion, offsetof(ext_interface_api, load_files));
        g_xml       = Get<ext_xml_api>("xml", kXmlVersion);
        g_net       = Get<ext_net_api>("net", kNetVersion);
        g_looks     = Get<ext_looks_api>("looks", kLooksVersion);
        // Each taken without its last function too: characters::HasEnd and variables::HasAny say so.
        g_characters = Get<ext_characters_api>("characters", kCharactersVersion, offsetof(ext_characters_api, end_connection));
        g_variables = Get<ext_variables_api>("variables", kVariablesVersion, offsetof(ext_variables_api, set_any_changed));
        g_spells    = Get<ext_spells_api>("spells", kSpellsVersion);
        g_items     = Get<ext_items_api>("items", kItemsVersion);
        g_sound     = Get<ext_sound_api>("sound", kSoundVersion);
        g_addons    = Get<ext_addons_api>("addons", kAddonsVersion);
        g_hooks     = Get<ext_hooks_api>("hooks", kHooksVersion);
        // Taken without its last three functions too: stages::HasClientModels and stages::HasBlur say which.
        g_stages    = Get<ext_stages_api>("stages", kStagesVersion, offsetof(ext_stages_api, client_model));
        // Taken without its last two functions too: amounts::HasItems and amounts::HasPoints say which.
        g_amounts   = Get<ext_amounts_api>("amounts", kAmountsVersion, offsetof(ext_amounts_api, set_enchantment_text));
        // Taken without its last functions too: drawing::HasPictures and those beside it say which.
        g_drawing   = Get<ext_drawing_api>("drawing", kDrawingVersion, offsetof(ext_drawing_api, set_picture));
        // Taken without its last three functions too: files::HasProvider, files::HasList and files::HasNumber say which.
        g_files.store(Get<ext_files_api>("files", kFilesVersion, offsetof(ext_files_api, set_provider)), std::memory_order_release);
        g_progress.store(Get<ext_progress_api>("progress", kProgressVersion), std::memory_order_release);
        // Taken without its last three functions too: rows::TakesSpells says so.
        g_rows.store(Get<ext_rows_api>("rows", kRowsVersion, offsetof(ext_rows_api, use_newer)), std::memory_order_release);
    }

    /// Lets go of the tables behind `get`: none is read from here on.
    inline void Release()
    {
        g_lua = nullptr, g_interface = nullptr, g_net = nullptr, g_widgets = nullptr, g_objects = nullptr;
        g_xml = nullptr, g_looks = nullptr, g_drawing = nullptr, g_characters = nullptr, g_variables = nullptr, g_spells = nullptr;
        g_items = nullptr, g_amounts = nullptr, g_sound = nullptr, g_addons = nullptr;
        g_stages = nullptr, g_hooks = nullptr;
        g_progress.store(nullptr, std::memory_order_release);
        g_rows.store(nullptr, std::memory_order_release);
        g_files.store(nullptr, std::memory_order_release);
    }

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

    namespace detail
    {
        inline void (*g_stage)(uint32_t)                                                     = nullptr;
        inline void (*g_frame)(void)                                                         = nullptr;
        inline int32_t (*g_call)(const ext_api* table, void (*thunk)(void* data), void* data) = nullptr;

        inline void OnStage(uint32_t stage)
        {
            const Back back;
            if (g_stage) g_stage(stage);
        }
        inline void OnFrame()
        {
            const Back back;
            if (g_frame) g_frame();
        }
        inline int32_t OnCall(const ext_api* table, void (*thunk)(void* data), void* data)
        {
            const Back back;
            if (g_call) return g_call(table, thunk, data);
            thunk(data);
            return 1;
        }
    }

    inline void SetStage(void (*fn)(uint32_t))
    {
        detail::g_stage = fn;
        g_host->set_stage(fn ? &detail::OnStage : nullptr);
    }
    inline void SetFrame(void (*fn)(void))
    {
        detail::g_frame = fn;
        g_host->set_frame(fn ? &detail::OnFrame : nullptr);
    }

    /// Every call of the client into a table goes through `fn`, one call for one batch of rows, of lives or of field
    /// changes: it calls thunk(data) and answers 1, or 0 when the extension of that table faulted. `table` is an
    /// address to tell the tables apart. Null: the client just calls. `thunk` is the client's, and the callbacks of
    /// the extension run inside it: a fault of the client's own in a batch is not told from the extension's.
    inline void SetCall(int32_t (*fn)(const ext_api* table, void (*thunk)(void* data), void* data))
    {
        if (fn) detail::g_call = fn;
        g_host->set_call(fn ? &detail::OnCall : nullptr);
        if (!fn) detail::g_call = nullptr;
    }

    /// Whether a function of an extension table runs on the calling thread. Any thread.
    inline bool InHostCode() { return g_host && g_host->in_host_code() != 0; }

    /// Whether a fault raised now on the calling thread is the client's: inside a function of the tables behind
    /// `get`, called through this file, or inside a function of an extension table. Any thread; it only reads.
    inline bool Faulting() { return t_inClient || (!t_wasInTable && InHostCode()); }

    /// owners::SetHostMark: the marks as they were, and none; then put back.
    inline uintptr_t Leave()
    {
        const uintptr_t before = (t_inClient ? 1u : 0u) | (t_wasInTable ? 2u : 0u);
        t_inClient             = false;
        t_wasInTable           = InHostCode();
        return before;
    }
    inline void Return(uintptr_t before) { t_inClient = (before & 1) != 0, t_wasInTable = (before & 2) != 0; }

    namespace tables
    {
        /// What a table must be for an extension to call it: this abi, and at least as long as declared here.
        inline bool Accepts(const ext_api* table)
        {
            return table->abi == kAbi && table->struct_size >= sizeof(ext_api);
        }

        /// One table under `name` ([a-z0-9_-], 1 to 31 characters, not open yet); null otherwise.
        inline const ext_api* Open(const char* name)
        {
            if (!g_host) return nullptr;
            const Into into;
            return g_host->open(name);
        }

        /// The client removes what the table registered, at once outside a phase of its frame, at the next frame
        /// inside one, and calls nothing of it again, from the call on. The table is not used after, but for a line
        /// logged from another thread, which the client drops.
        inline void Close(const ext_api* table)
        {
            if (!g_host || !table) return;
            const Into into;
            g_host->close(table);
        }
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
        /// The same table while a line can be logged through it. Read on any thread.
        inline std::atomic<const ext_api*> g_log{ nullptr };

        inline void OnLife(const ext_life* life)
        {
            const Back back;
            if (!life || !g_table || !g_watcher) return;
            bool self = false;
            if (life->event == kEnter || life->event == kLeave)
            {
                uint64_t own = 0;
                {
                    const Into into;
                    own = g_table->self(g_table);
                }
                for (uint32_t i = 0; own && !self && i < life->count; ++i) self = life->entities[i] == own;
            }
            g_watcher(life->event, life->map_id, self);
        }

        /// Opens the host's own table and has `fn` told the worlds and the players that enter and leave them, from
        /// the next frame on. Outside any callback of a table. False when the client opens none, opens one of another
        /// abi or too short to hold `self`, or refuses the watch: nothing is left open then.
        inline bool Watch(const char* name, Watcher fn)
        {
            const Into     into;
            const ext_api* table = g_host->open(name);
            if (!table) return false;
            if (table->abi == kAbi && table->struct_size >= offsetof(ext_api, self) + sizeof(table->self) &&
                table->on_life(table, kKindPlayer, &OnLife, nullptr) == 0)
            {
                g_table   = table;
                g_watcher = fn;
                if (table->struct_size >= offsetof(ext_api, log) + sizeof(table->log) && table->log)
                    g_log.store(table, std::memory_order_release);
                return true;
            }
            g_host->close(table);
            return false;
        }

        /// One line in the client's log, under the name of the host's table; in several when it is longer than the client
        /// keeps (511 characters). False when the table has no log, before Watch and from the close on. Any thread.
        inline bool Say(int32_t level, const char* text)
        {
            constexpr size_t kMost = 500;
            const ext_api*   table = g_log.load(std::memory_order_acquire);
            if (!table) return false;
            const Into into;
            // Its first word, "wxl-db2: ", says whose line it is: each part after the first has it again.
            const char* const colon = std::strstr(text, ": ");
            const size_t      whose = colon && colon - text < 64 && !std::memchr(text, ' ', size_t(colon - text)) ? size_t(colon - text) + 2 : 0;
            char              part[kMost + 1];
            std::memcpy(part, text, whose);
            size_t from = 0; // where the text goes in a part: the first has its name already
            for (size_t left = std::strlen(text); left;)
            {
                size_t length = left;
                if (length > kMost - from) length = wxl::WholeCharacters(text, kMost - from);
                std::memcpy(part + from, text, length);
                part[from + length] = '\0';
                table->log(table, level, part);
                text += length, left -= length;
                from = whose;
            }
            return true;
        }

        /// Say answers false from here on: before the table goes, whoever closes it.
        inline void Hush() { g_log.store(nullptr, std::memory_order_release); }

        /// Closes the table: the client calls nothing of it again. Never from inside one of its own callbacks, where
        /// the client only notes the close and goes on with the batch it is in.
        inline void Close()
        {
            Hush();
            if (g_table)
            {
                const Into into;
                g_host->close(g_table);
            }
            g_table   = nullptr;
            g_watcher = nullptr;
        }
    }

    namespace lua
    {
        using Function = ext_lua_fn;

        namespace detail
        {
            /// A function of this DLL the client calls with a script state, and what it is called with.
            struct Called
            {
                Function fn;
                void*    user;
            };
            /// A script error leaves it by a jump, its Back never ended: the Protect it jumps to puts the mark back.
            inline int OnCalled(void* state, void* context)
            {
                const Back  back;
                const auto* called = static_cast<const Called*>(context);
                return called->fn(state, called->user);
            }

            /// An AsOwn that found a taint. Main thread, as all that runs scripts.
            inline stack::Outermost g_taintAside;

            struct Own
            {
                void (*fn)(void*);
                void* user;
            };
            inline void OnOwn(void* context)
            {
                const Back  back;
                const auto* own = static_cast<const Own*>(context);
                own->fn(own->user);
            }
        }

        inline void* State()
        {
            if (!g_lua) return nullptr;
            const Into into;
            return g_lua->state();
        }
        inline int Top(void* s)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->top(s);
        }
        inline void SetTop(void* s, int index)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->set_top(s, index);
        }
        inline int CheckStack(void* s, int extra)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->check_stack(s, extra);
        }
        inline int Type(void* s, int index)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->type(s, index);
        }
        inline int ToBoolean(void* s, int index)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->to_boolean(s, index);
        }
        inline double ToNumber(void* s, int index)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->to_number(s, index);
        }
        inline const char* ToLString(void* s, int index, size_t* length)
        {
            if (!g_lua) return nullptr;
            const Into into;
            return g_lua->to_lstring(s, index, length);
        }
        inline int Next(void* s, int index)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->next(s, index);
        }
        inline void RawGetI(void* s, int index, int n)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->raw_geti(s, index, n);
        }
        inline void RawSet(void* s, int index)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->raw_set(s, index);
        }
        inline void PushNil(void* s)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->push_nil(s);
        }
        inline void PushBoolean(void* s, int value)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->push_boolean(s, value);
        }
        inline void PushNumber(void* s, double value)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->push_number(s, value);
        }
        inline void PushLString(void* s, const char* bytes, size_t length)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->push_lstring(s, bytes, length);
        }
        inline void CreateTable(void* s, int array, int records)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->create_table(s, array, records);
        }

        /// Raises a script error whose message starts with the "file:line:" of the script that called the registered
        /// function; it does not return. Only from inside Protect.
        inline void Error(void* s, const char* message)
        {
            if (!g_lua) return;
            const Into into;
            g_lua->error(s, message);
        }

        /// Calls fn(state, user) in a protected call, through a function of the client's own code. The top `args`
        /// values are its arguments and are removed. Answers the number of results, now on top, or -1 with the error
        /// value on top: a script error raised in `fn`, an answer of -1 from it (the value on its top is the error),
        /// or more results than its stack holds. A wrong use (no function, `args` under 0 or above the top) answers
        /// -1 with a message on top and calls nothing. An error's jump crosses the frames of `fn`. Code found tainted
        /// keeps its taint. Code found clean has afterwards the taint `fn` ended with, by a result or by an error: what an
        /// addon wrote and `fn` read is told to the script that called. Nothing is told inside AsOwn, and a client without
        /// GetGlobal (HasGlobals) puts the taint back as found.
        inline int Protect(void* s, int args, Function fn, void* user)
        {
            if (!g_lua) return 0;
            const detail::Called called{ fn, user };
            const Into           into;
            return g_lua->protect(s, args, fn ? &detail::OnCalled : nullptr, const_cast<detail::Called*>(&called));
        }

        /// Nonzero when no addon's taint is on the code that runs.
        inline int IsSecure(void* s)
        {
            if (!g_lua) return 0;
            const Into into;
            return g_lua->is_secure(s);
        }

        /// Runs fn(user) as the client's own code: the taint set aside, unable to rise while it runs, then put back
        /// as found. `fn` must return: a script error that left it would leave the taint aside.
        inline void AsOwn(void (*fn)(void*), void* user)
        {
            if (!g_lua) return;
            const detail::Own own{ fn, user };
            const Into        into;
            void* const       state = g_lua->state();
            const auto        run   = [&own, fn] { g_lua->as_own(fn ? &detail::OnOwn : nullptr, const_cast<detail::Own*>(&own)); };
            if (!state || g_lua->is_secure(state)) return run();
            detail::g_taintAside.Around([&](bool) { run(); });
        }

        /// Whether an AsOwn that is open found a taint and set it aside: an addon's code led here, though IsSecure says nothing of it.
        /// What the client itself sets aside, for a notice, is not seen here.
        inline bool TaintAside() { return detail::g_taintAside.Stands(); }

        /// Whether this client's table has Keep, CallKept, Drop, IsKept and Forward: all five, or none is used.
        inline bool HasKept() { return g_lua && g_lua->struct_size >= offsetof(ext_lua_api, get_global); }
        /// Keeps the script function at `index` alive: a number, 0 for anything that is not one. It raises nothing.
        inline uint64_t Keep(void* s, int index)
        {
            if (!HasKept()) return 0;
            const Into into;
            return g_lua->keep_function(s, index);
        }
        /// Calls a kept function in the client's protected call. push(state, user) runs inside it, pushes the
        /// arguments and answers how many; a script error it raises is the call's. Nonzero when the function
        /// returned; an error went through the client's error handler. A function kept with a taint runs under it,
        /// one kept without runs under the taint in place; the taint is then as it was before the call. The globals
        /// `this`, `event` and `arg1` are not set. The function may do anything, the drop of `kept` included.
        inline int CallKept(uint64_t kept, Function push, void* user)
        {
            if (!HasKept()) return 0;
            const detail::Called called{ push, user };
            const Into           into;
            return g_lua->call_function(kept, push ? &detail::OnCalled : nullptr, const_cast<detail::Called*>(&called));
        }
        inline void Drop(uint64_t kept)
        {
            if (!HasKept()) return;
            const Into into;
            g_lua->drop_function(kept);
        }
        /// Whether the value at `index` is the very one `kept` keeps. It raises nothing and leaves the taint as found.
        inline int IsKept(uint64_t kept, void* s, int index)
        {
            if (!HasKept()) return 0;
            const Into into;
            return g_lua->is_function(kept, s, index);
        }
        /// CallKept, with the values of `from` from `first` (counted from 1) to its top passed after those `push`
        /// pushed, as they are: each tells its own taint to the function, none to another copy or to the caller.
        /// `push` sees the stack it sees in CallKept. 0 with nothing called for a `first` below 1 and a `from` of
        /// another script context; 0 also when the function raised.
        inline int Forward(uint64_t kept, Function push, void* user, void* from, int first)
        {
            if (!HasKept()) return 0;
            const detail::Called called{ push, user };
            const Into           into;
            return g_lua->forward_function(kept, push ? &detail::OnCalled : nullptr, const_cast<detail::Called*>(&called),
                                           from, first);
        }

        /// Whether this client's table has GetGlobal, and its Protect leaves the taint its function ended with.
        inline bool HasGlobals() { return g_lua && g_lua->struct_size >= offsetof(ext_lua_api, get_global) + sizeof g_lua->get_global; }
        /// Pushes the value of a global of the context, read raw, and answers its Lua type: 0 with nil pushed for an
        /// absent one, -1 with nothing pushed when it could not be read. It raises nothing. Ask CheckStack for its one
        /// slot before. A value an addon wrote tells its taint to the code that runs, and from inside Protect to the
        /// code that called it; inside AsOwn nothing is told.
        inline int GetGlobal(void* s, const char* name)
        {
            if (!HasGlobals()) return -1;
            const Into into;
            return g_lua->get_global(s, name);
        }
    }

    namespace objects
    {
        namespace detail
        {
            inline void (*g_ended)(uint64_t) = nullptr;
            /// From inside the client, a collection included: nothing of the client is called in it.
            inline void OnEnded(uint64_t object)
            {
                const Back back;
                if (g_ended) g_ended(object);
            }
        }

        /// A type whose methods the client calls as functions it registered; 0 when refused: an empty or used name,
        /// a method without name or function, the same method twice. The client keeps the type for good, and so is
        /// the small record of each method. `ended` hears the end of each object, see ext_objects_api.
        inline uint32_t AddType(const char* name, const ext_method* methods, uint32_t count, void (*ended)(uint64_t))
        {
            if (!g_objects) return 0;
            detail::g_ended = ended;
            std::vector<ext_method> list;
            for (uint32_t i = 0; i < count; ++i)
                list.push_back(ext_method{ methods[i].name, &lua::detail::OnCalled,
                                           new lua::detail::Called{ methods[i].fn, methods[i].user } });
            const Into     into;
            const uint32_t type = g_objects->add_type(name, list.data(), count, &detail::OnEnded);
            if (!type)
                for (const ext_method& method : list) delete static_cast<lua::detail::Called*>(method.user);
            return type;
        }
        /// A new object, held once; 0 without a script state or memory. It raises nothing.
        inline uint64_t Create(uint32_t type)
        {
            if (!g_objects) return 0;
            const Into into;
            return g_objects->create(type);
        }
        /// The object of `type` at `index`; 0 for anything else. It raises nothing.
        inline uint64_t FromScript(void* s, int index, uint32_t type)
        {
            if (!g_objects) return 0;
            const Into into;
            return g_objects->from_script(s, index, type);
        }
        /// Pushes the object's userdata; 0, with nothing pushed, for one that is over.
        inline int Push(void* s, uint64_t object)
        {
            if (!g_objects) return 0;
            const Into into;
            return g_objects->push(s, object);
        }
        inline int Alive(uint64_t object)
        {
            if (!g_objects) return 0;
            const Into into;
            return g_objects->alive(object);
        }
        /// 1 held, 0 the object is over.
        inline int Hold(uint64_t object)
        {
            if (!g_objects) return 0;
            const Into into;
            return g_objects->hold(object);
        }
        inline void Release(uint64_t object)
        {
            if (!g_objects) return;
            const Into into;
            g_objects->release(object);
        }
    }

    namespace widgets
    {
        /// The handle of the widget at `index`; 0 for anything else. It raises nothing.
        inline uint64_t FromScript(void* s, int index)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->from_script(s, index);
        }
        /// Pushes the widget's script object; 0, with nothing pushed, for a handle that no longer answers.
        inline int Push(void* s, uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->push(s, widget);
        }
        inline int Alive(uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->alive(widget);
        }
        /// The name GetObjectType answers, valid for the whole session; null for a handle that no longer answers.
        inline const char* Type(uint64_t widget)
        {
            if (!g_widgets) return nullptr;
            const Into into;
            return g_widgets->type(widget);
        }
        inline int IsType(uint64_t widget, const char* type)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->is_type(widget, type);
        }
        /// Copy it at once: the next call of the client may end it.
        inline const char* Name(uint64_t widget)
        {
            if (!g_widgets) return nullptr;
            const Into into;
            return g_widgets->name(widget);
        }
        /// 0 for a parent no script can see.
        inline uint64_t Parent(uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->parent(widget);
        }
        inline int Shown(uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->shown(widget);
        }
        inline int Visible(uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->visible(widget);
        }
        /// The rectangle after the pending layout, which may run OnSizeChanged scripts: they may change or destroy
        /// any widget, the one asked included, and then there is no rectangle. Nothing of this DLL walks a list of
        /// its own around this call.
        inline int Rect(uint64_t widget, float* left, float* bottom, float* width, float* height)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->rect(widget, left, bottom, width, height);
        }
        inline float Scale(uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->scale(widget);
        }
        inline float Alpha(uint64_t widget)
        {
            if (!g_widgets) return 0;
            const Into into;
            return g_widgets->alpha(widget);
        }

        /// Whether this client's table has MouseFocus.
        inline bool HasMouse() { return g_widgets && g_widgets->struct_size >= offsetof(ext_widgets_api, mouse_focus) + sizeof g_widgets->mouse_focus; }
        /// The frame under the mouse, 0 for none.
        inline uint64_t MouseFocus()
        {
            if (!HasMouse()) return 0;
            const Into into;
            return g_widgets->mouse_focus();
        }

        namespace detail
        {
            inline void (*g_sized)(uint64_t tooltip) = nullptr;
            inline void (*g_ended)(uint64_t widget)  = nullptr;
            inline void (*g_ready)(uint64_t frame)   = nullptr;
            inline void (*g_button)(uint64_t frame, uint32_t button, int down) = nullptr;

            inline void OnSized(uint64_t tooltip)
            {
                const Back back;
                if (g_sized) g_sized(tooltip);
            }
            inline void OnEnded(uint64_t widget)
            {
                const Back back;
                if (g_ended) g_ended(widget);
            }
            inline void OnReady(uint64_t frame)
            {
                const Back back;
                if (g_ready) g_ready(frame);
            }
            inline void OnButton(uint64_t frame, uint32_t button, int down)
            {
                const Back back;
                if (g_button) g_button(frame, button, down);
            }
        }

        /// Whether this client's table has TooltipLine and SetTooltipSized, and whether it has SetEnded.
        inline bool HasTooltips()
        {
            return g_widgets && g_widgets->struct_size >= offsetof(ext_widgets_api, set_tooltip_sized) + sizeof g_widgets->set_tooltip_sized;
        }
        inline bool HasEnds() { return g_widgets && g_widgets->struct_size >= offsetof(ext_widgets_api, set_ended) + sizeof g_widgets->set_ended; }
        /// The font string of a line, counted from 1; 0 for none.
        inline uint64_t TooltipLine(uint64_t tooltip, uint32_t line, int right)
        {
            if (!HasTooltips()) return 0;
            const Into into;
            return g_widgets->tooltip_line(tooltip, line, right);
        }
        /// `fn` is told each tooltip whose size was computed, before its layout. Null: none.
        inline int SetTooltipSized(void (*fn)(uint64_t tooltip))
        {
            if (!HasTooltips()) return 0;
            if (fn) detail::g_sized = fn;
            const Into into;
            return g_widgets->set_tooltip_sized(fn ? &detail::OnSized : nullptr);
        }
        /// `fn` is told each handle that ended, and may call nothing of the client: every table refuses until it returns. Null: none.
        inline int SetEnded(void (*fn)(uint64_t widget))
        {
            if (!HasEnds()) return 0;
            if (fn) detail::g_ended = fn;
            const Into into;
            return g_widgets->set_ended(fn ? &detail::OnEnded : nullptr);
        }

        /// Whether this client's table has the two below.
        inline bool HasModels()
        {
            return g_widgets && g_widgets->struct_size >= offsetof(ext_widgets_api, set_model_outfit) + sizeof g_widgets->set_model_outfit;
        }
        /// What a model frame shows; 0 for nothing. A script of the frame may run inside, as inside the one below.
        inline int SetModelDisplay(uint64_t frame, uint32_t display)
        {
            if (!HasModels()) return 0;
            const Into into;
            return g_widgets->set_model_display(frame, display);
        }
        /// What the models of outfit->display wear in it; null takes it off.
        inline int SetModelOutfit(uint64_t frame, const ext_model_outfit* outfit)
        {
            if (!HasModels()) return 0;
            const Into into;
            return g_widgets->set_model_outfit(frame, outfit);
        }

        /// Whether this client's table has those below.
        inline bool HasTypes()
        {
            return g_widgets && g_widgets->struct_size >= offsetof(ext_widgets_api, run_script) + sizeof g_widgets->run_script;
        }
        /// What the models of the frame play; an animation of -1: they stand.
        inline int SetModelAnimation(uint64_t frame, int32_t animation, int32_t variation)
        {
            if (!HasTypes()) return 0;
            const Into into;
            return g_widgets->set_model_animation(frame, animation, variation);
        }
        /// Whether its model stays while it is hidden. A script of the frame may run inside.
        inline int KeepModel(uint64_t frame, int on)
        {
            if (!HasTypes()) return 0;
            const Into into;
            return g_widgets->keep_model(frame, on);
        }
        /// `fn` is told each model that can be drawn, before the interface is. Null: none.
        inline int SetModelReady(void (*fn)(uint64_t frame))
        {
            if (!HasTypes()) return 0;
            if (fn) detail::g_ready = fn;
            const Into into;
            return g_widgets->set_model_ready(fn ? &detail::OnReady : nullptr);
        }
        /// `fn` is told each button of the mouse, before the frame gets it. Null: none.
        inline int SetMouseButton(void (*fn)(uint64_t frame, uint32_t button, int down))
        {
            if (!HasTypes()) return 0;
            if (fn) detail::g_button = fn;
            const Into into;
            return g_widgets->set_mouse_button(fn ? &detail::OnButton : nullptr);
        }
        inline int ThumbHeld(uint64_t slider)
        {
            if (!HasTypes()) return 0;
            const Into into;
            return g_widgets->thumb_held(slider);
        }
        inline int DeclareScript(const char* kind, const char* name, const char* arguments)
        {
            if (!HasTypes()) return 0;
            const Into into;
            return g_widgets->declare_script(kind, name, arguments);
        }
        /// Whether this client's table has SetMouse too.
        inline bool HasMousePast()
        {
            return g_widgets && g_widgets->struct_size >= offsetof(ext_widgets_api, set_mouse) + sizeof g_widgets->set_mouse;
        }
        /// What of the mouse goes past the frame: 1, 0 or -1, and then the scripts of the refusal have run inside.
        inline int SetMouse(uint64_t frame, uint32_t flags, uint32_t buttons)
        {
            if (!HasMousePast()) return 0;
            const Into into;
            return g_widgets->set_mouse(frame, flags, buttons);
        }
        /// Nonzero when a script ran. The `count` values on top of the stack go in any case.
        inline int RunScript(uint64_t frame, const char* name, int count)
        {
            if (!HasTypes()) return 0;
            const Into into;
            return g_widgets->run_script(frame, name, count);
        }
    }

    namespace ui
    {
        /// The values of `where`, the same as the wxl.interface service's.
        constexpr uint32_t kGlue = 1, kGame = 2, kAddon = 4;
        /// The most files of one LoadFiles.
        constexpr uint32_t kFilesMost = 1024;

        namespace detail
        {
            inline void (*g_eventNames)(uint32_t where, const char* const** names, uint32_t* count) = nullptr;
            inline void (*g_load)(uint32_t where, int after, const char* toc, const char* addon)    = nullptr;
            inline void (*g_loginClosing)()                                                         = nullptr;

            inline void OnEventNames(uint32_t where, const char* const** names, uint32_t* count)
            {
                const Back back;
                if (g_eventNames) g_eventNames(where, names, count);
            }
            inline void OnLoad(uint32_t where, int after, const char* toc, const char* addon)
            {
                const Back back;
                if (g_load) g_load(where, after, toc, addon);
            }
            inline void OnLoginClosing()
            {
                const Back back;
                if (g_loginClosing) g_loginClosing();
            }
        }

        /// A global function in every script context from now on, the one in place included; the client writes it
        /// again, over its own functions, before the first file of each glue and game load. The client calls
        /// fn(state, user) from a function of its own, unprotected: Protect is the first thing `fn` does. An answer of
        /// -1 raises the value on top as the script error. The client keeps the function for good, and so is the
        /// small record of each registration it took. A client that has the "objects" table takes "Table.Name" too: a
        /// field of that global table, made when absent. It writes at once when a script state exists, so a name is
        /// registered when it is added and never again at a load: that would erase what an addon put in its place.
        inline int RegisterFunction(const char* name, lua::Function fn, void* user)
        {
            if (!g_interface || !fn) return 0;
            auto*      called = new lua::detail::Called{ fn, user };
            const Into into;
            const int  taken = g_interface->register_function(name, &lua::detail::OnCalled, called);
            if (!taken) delete called;
            return taken;
        }
        /// `fn` sees each table of event names before the client makes its events of it, and may put a longer one
        /// in place, the client's names first and unmoved: the same pointers. A table that does not follow this is
        /// refused whole. The client copies the added names during the call. Null: none.
        inline void SetEventNames(void (*fn)(uint32_t where, const char* const** names, uint32_t* count))
        {
            if (!g_interface) return;
            detail::g_eventNames = fn;
            const Into into;
            g_interface->set_event_names(fn ? &detail::OnEventNames : nullptr);
        }
        inline int32_t EventIndex(const char* name, int32_t hint)
        {
            if (!g_interface) return -1;
            const Into into;
            return g_interface->event_index(name, hint);
        }
        /// On the stack the event's name then its arguments, `count` counting both; they stay there.
        inline void SignalEvent(void* s, uint32_t index, int count)
        {
            if (!g_interface) return;
            const Into into;
            g_interface->signal_event(s, index, count);
        }
        /// `fn` is called before the first file of a load (`after` 0) and after its last (1), as the client's own
        /// code. Null: none.
        inline void SetLoad(void (*fn)(uint32_t where, int after, const char* toc, const char* addon))
        {
            if (!g_interface) return;
            detail::g_load = fn;
            const Into into;
            g_interface->set_load(fn ? &detail::OnLoad : nullptr);
        }
        inline void Execute(const char* source, const char* name)
        {
            if (!g_interface) return;
            const Into into;
            g_interface->execute(source, name);
        }

        /// Whether this client's table has the three functions below: they came together.
        inline bool HasLogin()
        {
            return g_interface && g_interface->struct_size >= offsetof(ext_interface_api, set_login_closing) + sizeof g_interface->set_login_closing;
        }
        /// The files at once, in this order, from the archives alone and as the client's own code: 1 when they were gone through,
        /// `failed` then being how many did not load; 0, with nothing written, when this client cannot do it here and now. The
        /// scripts of the files run inside, and may come back in here. The client copies the names.
        inline int LoadFiles(const char* const* files, uint32_t count, const char* addon, uint32_t* failed)
        {
            if (!HasLogin()) return 0;
            const Into into;
            return g_interface->load_files(files, count, addon, failed);
        }
        /// Whether the login screens have the type of the tooltips, from their next load on.
        inline int SetLoginTooltip(bool on)
        {
            if (!HasLogin()) return 0;
            const Into into;
            return g_interface->set_login_tooltip(on ? 1 : 0);
        }
        /// `fn` is called when the login screens are about to end, for the game or a reload, with all of them still there; as the
        /// client's own code. Not when the client closes. Null: none.
        inline void SetLoginClosing(void (*fn)())
        {
            if (!HasLogin()) return;
            detail::g_loginClosing = fn;
            const Into into;
            g_interface->set_login_closing(fn ? &detail::OnLoginClosing : nullptr);
        }
    }

    namespace xml
    {
        /// The moments of a level, and the one of the whole object, whose node may be null.
        constexpr uint32_t kBefore = 1, kAfter = 2, kWhole = 3, kBase = 4;
        constexpr uint32_t kMoments = 1u << kBefore | 1u << kAfter | 1u << kWhole | 1u << kBase;

        using Element = void (*)(uint32_t moment, uint64_t widget, const ext_xml_node* node);
        using Done    = void (*)(uint64_t widget, int complete);
        using Parsed  = void (*)(const char* file, ext_xml_node* root);
        using Source  = int (*)(const char* file, const char* text, size_t size, const char** other, size_t* otherSize);

        namespace detail
        {
            inline Element g_element = nullptr;
            inline Done    g_done    = nullptr;
            inline Parsed  g_parsed  = nullptr;
            inline Source  g_source  = nullptr;

            inline void OnParsed(const char* file, ext_xml_node* root)
            {
                const Back back;
                if (g_parsed) g_parsed(file, root);
            }
            inline int OnSource(const char* file, const char* text, size_t size, const char** other, size_t* otherSize)
            {
                const Back back;
                return g_source ? g_source(file, text, size, other, otherSize) : 0;
            }

            inline void OnElement(uint32_t moment, uint64_t widget, const ext_xml_node* node)
            {
                const Back back;
                if (g_element) g_element(moment, widget, node);
            }
            inline void OnDone(uint64_t widget, int complete)
            {
                const Back back;
                if (g_done) g_done(widget, complete);
            }
        }

        /// Whether this client tells the four moments above.
        inline bool HasMoments() { return g_xml && (g_xml->moments & kMoments) == kMoments; }

        /// `fn` hears the moments of each object; null: none, and a load costs the client nothing for it. A call that
        /// runs goes on to its end.
        inline void SetElement(Element fn)
        {
            if (!g_xml) return;
            detail::g_element = fn;
            const Into into;
            g_xml->set_element(fn ? &detail::OnElement : nullptr);
        }
        /// `fn` hears the end of each outermost load, and whether its object is whole and alive. Null: none.
        inline void SetDone(Done fn)
        {
            if (!g_xml) return;
            detail::g_done = fn;
            const Into into;
            g_xml->set_done(fn ? &detail::OnDone : nullptr);
        }
        /// `fn` hears each interface file once parsed, and may change its tree. Null: none.
        inline void SetParsed(Parsed fn)
        {
            if (!g_xml) return;
            detail::g_parsed = fn;
            const Into into;
            g_xml->set_parsed(fn ? &detail::OnParsed : nullptr);
        }
        /// `fn` hears each script file once read, and may answer nonzero with another text, copied then. Null: none.
        inline void SetSource(Source fn)
        {
            if (!g_xml) return;
            detail::g_source = fn;
            const Into into;
            g_xml->set_source(fn ? &detail::OnSource : nullptr);
        }

        // The changes, in the function of SetParsed that runs, on the elements of its file; 0 or null for any other.
        inline int SetName(ext_xml_node* node, const char* name)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->set_name(node, name);
        }
        inline int SetText(ext_xml_node* node, const char* text)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->set_text(node, text);
        }
        inline int SetAttribute(ext_xml_node* node, const char* key, const char* value)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->set_attribute(node, key, value);
        }
        inline ext_xml_node* Add(ext_xml_node* parent, ext_xml_node* before, const char* name)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->add(parent, before, name);
        }
        inline ext_xml_node* Copy(const ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->copy(node, parent, before);
        }
        inline int Move(ext_xml_node* node, ext_xml_node* parent, ext_xml_node* before)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->move(node, parent, before);
        }
        inline int Remove(ext_xml_node* node)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->remove(node);
        }

        // An element, in the call that gave it. None of them touches the script state or the taint.
        inline const char* Name(const ext_xml_node* node)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->name(node);
        }
        inline const char* Text(const ext_xml_node* node)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->text(node);
        }
        inline const char* Attribute(const ext_xml_node* node, const char* key)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->attribute(node, key);
        }
        inline int AttributeAt(const ext_xml_node* node, uint32_t index, const char** key, const char** value)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->attribute_at(node, index, key, value);
        }
        inline ext_xml_node* Parent(const ext_xml_node* node)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->parent(node);
        }
        inline ext_xml_node* FirstChild(const ext_xml_node* node)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->first_child(node);
        }
        inline ext_xml_node* Next(const ext_xml_node* node)
        {
            if (!g_xml) return nullptr;
            const Into into;
            return g_xml->next(node);
        }

        /// Reads the template `name` into `widget` as one more level: a texture, a font string, an animation group or
        /// an animation, at kBefore or kAfter of this very widget. The element function is entered again before it
        /// returns. It raises nothing, and leaves the taint as found.
        inline int LoadTemplate(uint64_t widget, const char* name)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->load_template(widget, name);
        }

        /// A number for the taint of the level told now, for this very widget: 1 for none, 0 for no answer. The same
        /// one for the same taint until the client closes.
        inline uint64_t LevelTaint(uint64_t widget)
        {
            if (!g_xml) return 0;
            const Into into;
            return g_xml->level_taint(widget);
        }
        /// Runs fn(data) with the taint of a number LevelTaint answered, from the element and the done function alone.
        /// What `fn` reads can taint it further; the taint and the stack are put back after it. 0, with `fn` not
        /// called, for any other number. What runs inside lua::AsOwn or ui::Execute has the taint set aside: neither is
        /// used under it.
        inline int RunWith(uint64_t taint, void (*fn)(void*), void* data)
        {
            if (!g_xml || !fn) return 0;
            const lua::detail::Own own{ fn, data };
            const Into             into;
            return g_xml->run_with(taint, &lua::detail::OnOwn, const_cast<lua::detail::Own*>(&own));
        }
    }

    namespace net
    {
        namespace detail
        {
            inline int (*g_receive)(uint32_t opcode, uint32_t time, const uint8_t* body, uint32_t size) = nullptr;

            inline int OnReceive(uint32_t opcode, uint32_t time, const uint8_t* body, uint32_t size)
            {
                const Back back;
                return g_receive ? g_receive(opcode, time, body, size) : 0;
            }

            inline void (*g_characterCreate)() = nullptr;

            inline void OnCharacterCreate()
            {
                const Back back;
                if (g_characterCreate) g_characterCreate();
            }
        }

        inline uint32_t FirstOpcode()
        {
            if (!g_net) return 0;
            const Into into;
            return g_net->first_opcode();
        }
        /// `fn` gets every whole message from FirstOpcode() on, its body after the opcode; nonzero: taken. Null: none.
        inline void SetReceive(int (*fn)(uint32_t opcode, uint32_t time, const uint8_t* body, uint32_t size))
        {
            if (!g_net) return;
            detail::g_receive = fn;
            const Into into;
            g_net->set_receive(fn ? &detail::OnReceive : nullptr);
        }
        inline int Connected()
        {
            if (!g_net) return 0;
            const Into into;
            return g_net->connected();
        }
        /// The longest body Send takes: with the opcode, what a size on two bytes can say.
        constexpr uint32_t kSendMax = 0x7FFB;
        /// 1, or 0 when not connected or when the body is longer than kSendMax.
        inline int Send(uint32_t opcode, const void* body, uint32_t size)
        {
            if (!g_net) return 0;
            const Into into;
            return g_net->send(opcode, body, size);
        }
        /// `fn` is called when the client is about to ask for a new character, before its own message is built: one
        /// sent from it goes first. The client gives up after it when it is not connected. Null: none.
        inline void SetCharacterCreate(void (*fn)())
        {
            if (!g_net) return;
            detail::g_characterCreate = fn;
            const Into into;
            g_net->set_character_create(fn ? &detail::OnCharacterCreate : nullptr);
        }
    }

    namespace files
    {
        // Those of any thread read the table once: a call that began before the tables were let go ends in the client, which waits for it.

        enum : int { kOk = 0, kNotFound = 1, kTooLarge = 2, kNotRead = 3 };

        /// For Read and Exists: the file of this very name, the resolver of names not asked.
        constexpr uint32_t kRaw = 1;
        /// For Read: the archives and the folders the client opened as such, never a loose file nor what a provider has.
        constexpr uint32_t kArchives = 2;
        /// The size of `other` in a resolver of names.
        constexpr uint32_t kNameSize = 260;

        /// A `write` and what it is called with: the host's on the way back from the client, the client's on the way
        /// into it.
        struct Writer
        {
            void (*write)(void* user, const void* bytes, uint32_t size);
            void* user;
        };

        namespace detail
        {
            /// Read on any thread while the client asks, written on the main thread: the client stops asking before
            /// the one in place is forgotten.
            inline std::atomic<ext_file_resolver> g_resolver{ nullptr };
            inline std::atomic<int (*)(const char* name, const Writer* writer)> g_provider{ nullptr };

            struct Listing
            {
                void (*fn)(void* user, const char* name, int isFolder);
                void* user;
            };
            inline void OnName(void* user, const char* name, int isFolder)
            {
                const Back  back;
                const auto* listing = static_cast<const Listing*>(user);
                listing->fn(listing->user, name, isFolder);
            }

            inline void OnWrite(void* user, const void* bytes, uint32_t size)
            {
                const Back  back;
                const auto* writer = static_cast<const Writer*>(user);
                writer->write(writer->user, bytes, size);
            }
            inline int OnResolve(const char* name, char* other, uint32_t size)
            {
                const Back back;
                const auto fn = g_resolver.load(std::memory_order_acquire);
                return fn ? fn(name, other, size) : 0;
            }
            inline int OnProvide(const char* name, void (*write)(void* user, const void* bytes, uint32_t size), void* user)
            {
                const Back   back;
                const Writer writer{ write, user };
                const auto   fn = g_provider.load(std::memory_order_acquire);
                return fn ? fn(name, &writer) : 0;
            }
        }

        /// The whole file in one call of `write`, none for an empty file; with no flag, the copy the client itself
        /// would open. Any thread. `write` runs while the client reads: it raises no script error and calls no
        /// function of the client.
        inline int Read(const char* name, uint32_t flags, uint32_t maxSize, void (*write)(void*, const void*, uint32_t),
                        void* user)
        {
            const auto* table = g_files.load(std::memory_order_acquire);
            if (!table) return kNotFound;
            const Writer writer{ write, user };
            const Into   into;
            return table->read(name, flags, maxSize, write ? &detail::OnWrite : nullptr, const_cast<Writer*>(&writer));
        }
        /// Nonzero when the client would find the file. Any thread.
        inline int Exists(const char* name, uint32_t flags)
        {
            const auto* table = g_files.load(std::memory_order_acquire);
            if (!table) return 0;
            const Into into;
            return table->exists(name, flags);
        }
        /// One resolver for every name the client looks for without naming an archive, but a read with kRaw and what
        /// a resolver or a provider asks itself. For a name of the code of the interface (under Interface\FrameXML
        /// or Interface\GlueXML) the client takes the answer only when it is another such name. It runs on any
        /// thread, two at once. Null: none. Main thread, never from a resolver or a provider; it returns once no
        /// thread is inside the one in place before.
        inline void SetResolver(ext_file_resolver fn)
        {
            const auto* table = g_files.load(std::memory_order_acquire);
            if (!table) return;
            if (fn) detail::g_resolver.store(fn, std::memory_order_release);
            {
                const Into into;
                table->set_resolver(fn ? &detail::OnResolve : nullptr);
            }
            if (!fn) detail::g_resolver.store(nullptr, std::memory_order_release);
        }

        /// The table when it holds the member at `offset`, else null.
        inline const ext_files_api* TableWith(size_t offset)
        {
            const auto* table = g_files.load(std::memory_order_acquire);
            return table && table->struct_size >= offset + sizeof(void*) ? table : nullptr;
        }

        /// Whether this client's table has List.
        inline bool HasList() { return TableWith(offsetof(ext_files_api, list)) != nullptr; }
        /// The names right inside `folder`, "" for the top one, of the archives and of the folders opened as such. 0 for a folder the
        /// client does not take. `fn` runs while the client reads: it calls no function of the client.
        inline int List(const char* folder, void (*fn)(void* user, const char* name, int isFolder), void* user)
        {
            const auto* table = TableWith(offsetof(ext_files_api, list));
            if (!table) return 0;
            const detail::Listing listing{ fn, user };
            const Into            into;
            return table->list(folder, &detail::OnName, const_cast<detail::Listing*>(&listing));
        }

        /// Whether this client's table has Number, and with it knows files by their numbers.
        inline bool HasNumber() { return TableWith(offsetof(ext_files_api, number)) != nullptr; }
        /// The number of the file the client would open for a name, or 0: no such file, or none whose number it knows. Digits answer
        /// themselves when that file is there. It may ask the resolver and the provider, on the calling thread. Any thread.
        inline uint32_t Number(const char* name)
        {
            const auto* table = TableWith(offsetof(ext_files_api, number));
            if (!table) return 0;
            const Into into;
            return table->number(name);
        }

        /// Whether this client's table has SetProvider.
        inline bool HasProvider() { return TableWith(offsetof(ext_files_api, set_provider)) != nullptr; }
        /// One provider, asked after the resolver, with the name it gave, before the disk and the archives; never
        /// for the code of the interface, neither for the name asked nor for the one the resolver gave. It runs on
        /// any thread, two at once; `writer` is null when the client only asks whether the file exists, and else
        /// goes to Write, once, with all the bytes. Null: none. Main thread, never from a resolver or a provider; it
        /// returns once no thread is inside the one in place before.
        inline void SetProvider(int (*fn)(const char* name, const Writer* writer))
        {
            const auto* table = TableWith(offsetof(ext_files_api, set_provider));
            if (!table) return;
            if (fn) detail::g_provider.store(fn, std::memory_order_release);
            {
                const Into into;
                table->set_provider(fn ? &detail::OnProvide : nullptr);
            }
            if (!fn) detail::g_provider.store(nullptr, std::memory_order_release);
        }
        /// Hands the bytes of a provided file to the client, which copies them during the call.
        inline void Write(const Writer* writer, const void* bytes, uint32_t size)
        {
            const Into into;
            writer->write(writer->user, bytes, size);
        }
        /// Whether the client asked for the bytes, and not only whether the file exists.
        inline bool Wants(const Writer* writer) { return writer && writer->write; }
    }

    namespace progress
    {
        // Any thread, two at once. Each reads the table once: a call that began before the tables were let go ends
        // in the client, which answers 0 for a window that is closed.

        /// A window, or 0. The client reads `desc` and its texts during the call: they are the caller's own memory.
        inline uint64_t Open(const ext_progress_desc* desc)
        {
            const auto* table = g_progress.load(std::memory_order_acquire);
            if (!table) return 0;
            const Into into;
            return table->open(desc);
        }
        /// 1, or 0 for a window that is not open. A null `message` leaves the text as it is.
        inline int Update(uint64_t handle, uint32_t current, uint32_t total, const char* message)
        {
            const auto* table = g_progress.load(std::memory_order_acquire);
            if (!table) return 0;
            const Into into;
            return table->update(handle, current, total, message);
        }
        inline int IsCancelled(uint64_t handle)
        {
            const auto* table = g_progress.load(std::memory_order_acquire);
            if (!table) return 0;
            const Into into;
            return table->is_cancelled(handle);
        }
        /// 1 once the window is gone, or 0 for one that is not open.
        inline int Close(uint64_t handle)
        {
            const auto* table = g_progress.load(std::memory_order_acquire);
            if (!table) return 0;
            const Into into;
            return table->close(handle);
        }
    }

    namespace rows
    {
        // Any thread, two at once. Each reads the table once. A table of the client, a place and a column are held against
        // what there is by the client itself.

        /// Whether the client gives its rows, read or not yet.
        inline bool Serving() { return g_rows.load(std::memory_order_acquire) != nullptr; }

        /// The table of a name, in either case; null when the client does not hold it or has not read its tables.
        inline const void* Find(const char* name, ext_rows_table& out)
        {
            out               = ext_rows_table{};
            out.struct_size   = sizeof out;
            const auto* table = g_rows.load(std::memory_order_acquire);
            if (!table) return nullptr;
            const Into into;
            return table->find(name, &out);
        }
        /// The place of the last row of a number, or kNoRow.
        inline uint32_t Place(const void* held, int32_t id)
        {
            const auto* table = g_rows.load(std::memory_order_acquire);
            if (!table) return kNoRow;
            const Into into;
            return table->place(held, id);
        }
        /// The number of the row at a place, which is the place in a file without a column for it.
        inline bool Id(const void* held, uint32_t place, int32_t& out)
        {
            const auto* table = g_rows.load(std::memory_order_acquire);
            if (!table) return false;
            const Into into;
            return table->id(held, place, &out) != 0;
        }
        /// The 32 bits of a column, one of a byte widened without its sign; false for a text.
        inline bool Number(const void* held, uint32_t place, uint32_t column, uint32_t& out)
        {
            const auto* table = g_rows.load(std::memory_order_acquire);
            if (!table) return false;
            const Into into;
            return table->number(held, place, column, &out) != 0;
        }
        /// "" for an empty text, null for a column that is none. Any column of a localised text gives the client's language.
        inline const char* Text(const void* held, uint32_t place, uint32_t column)
        {
            const auto* table = g_rows.load(std::memory_order_acquire);
            if (!table) return nullptr;
            const Into into;
            return table->text(held, place, column);
        }

        // The spells given to the client: main thread.

        /// Flags of ext_spell_effect::has and of ext_spell::has, and the highest number of a spell, the same as the wxl.given-spells service's.
        constexpr uint32_t kEffectRadius = 1, kSpellCastTime = 1, kSpellDuration = 2, kSpellRange = 4, kSpellIdMost = 0xFFFFFF;

        namespace detail
        {
            inline void (*g_giver)() = nullptr;

            inline void OnGive()
            {
                const Back back;
                if (g_giver) g_giver();
            }
        }

        /// Whether the client takes spells; an older one has a shorter table.
        inline bool TakesSpells()
        {
            const auto* table = g_rows.load(std::memory_order_acquire);
            return table && table->struct_size >= offsetof(ext_rows_api, give_spells) + sizeof table->give_spells;
        }
        /// `fn` is called once, when the client has read its tables. Null: nobody. 0 once it has begun to read them.
        inline int SetGiver(void (*fn)())
        {
            if (!TakesSpells()) return 0;
            if (fn) detail::g_giver = fn;
            const Into into;
            return g_rows.load(std::memory_order_acquire)->set_giver(fn ? &detail::OnGive : nullptr);
        }
        /// How many the client took; 0 outside of its call of the giver.
        inline uint32_t GiveSpells(const ext_spell* spells, uint32_t count)
        {
            if (!TakesSpells()) return 0;
            const Into into;
            return g_rows.load(std::memory_order_acquire)->give_spells(spells, count);
        }
    }

    namespace looks
    {
        namespace detail
        {
            inline void (*g_shown)(uint64_t subject, uint32_t revision) = nullptr;

            inline void OnShown(uint64_t subject, uint32_t revision)
            {
                const Back back;
                if (g_shown) g_shown(subject, revision);
            }
        }

        /// The list's revision; 0 when the client has no newer looks, or has not read its tables yet.
        inline uint32_t Set(uint64_t subject, const ext_look_choice* choices, uint32_t count)
        {
            if (!g_looks) return 0;
            const Into into;
            return g_looks->set(subject, choices, count);
        }
        /// The subject's revision; 0 for one that never had a list.
        inline uint32_t Clear(uint64_t subject)
        {
            if (!g_looks) return 0;
            const Into into;
            return g_looks->clear(subject);
        }
        inline bool State(uint64_t subject, ext_look_state& out)
        {
            out = ext_look_state{};
            if (!g_looks) return false;
            const Into into;
            return g_looks->state(subject, &out, sizeof out) != 0;
        }
        /// The count of the list; at most `capacity` entries and fates are written, each to a place that may be null.
        inline uint32_t List(uint64_t subject, ext_look_choice* out, uint32_t* fates, uint32_t capacity)
        {
            if (!g_looks) return 0;
            const Into into;
            return g_looks->list(subject, out, fates, capacity);
        }
        /// The same for the whole look, one choice an option; 0 without a character of a newer model.
        inline uint32_t Shown(uint64_t subject, ext_look_choice* out, uint32_t capacity)
        {
            if (!g_looks) return 0;
            const Into into;
            return g_looks->shown(subject, out, capacity);
        }
        /// `fn` is told each look shown whole, between two frames, never from inside Set or Clear. Null: none.
        inline void SetShown(void (*fn)(uint64_t subject, uint32_t revision))
        {
            if (!g_looks) return;
            detail::g_shown = fn;
            const Into into;
            g_looks->set_shown(fn ? &detail::OnShown : nullptr);
        }
    }

    namespace characters
    {
        /// The states of a list, what was asked and how it ended, the same as the wxl.characters service's.
        constexpr uint32_t kAsked = 1, kArrived = 2, kFailed = 3, kChanged = 4, kEmptied = 5, kShown = 6;
        constexpr uint32_t kCreation = 1, kDeletion = 2, kCustomization = 3, kRace = 4, kFaction = 5;
        constexpr uint32_t kRefused = 0, kDone = 1, kEnded = 2;
        constexpr uint32_t kMost = 255, kStockLimit = 10, kLookBytes = 5;

        namespace detail
        {
            inline void (*g_list)(const ext_character_list* list)       = nullptr;
            inline int (*g_answer)(const ext_character_answer* answer) = nullptr;

            inline void OnList(const ext_character_list* list)
            {
                const Back back;
                if (g_list) g_list(list);
            }
            inline int OnAnswer(const ext_character_answer* answer)
            {
                const Back back;
                return g_answer ? g_answer(answer) : 0;
            }
        }

        /// `fn` is told each state of the list. While one is set the event CHARACTER_LIST_UPDATE has an argument. Null: none.
        inline int SetList(void (*fn)(const ext_character_list* list))
        {
            if (!g_characters) return 0;
            if (fn) detail::g_list = fn;
            const Into into;
            return g_characters->set_list(fn ? &detail::OnList : nullptr);
        }
        /// `fn` is told the end of each request asked while it is set, and answers whether it shows a refusal. Null: none, and the
        /// requests that run are forgotten.
        inline int SetAnswer(int (*fn)(const ext_character_answer* answer))
        {
            if (!g_characters) return 0;
            if (fn) detail::g_answer = fn;
            const Into into;
            return g_characters->set_answer(fn ? &detail::OnAnswer : nullptr);
        }
        /// These first from the next list on, a count of 0 for the server's order. The client copies them.
        inline int SetOrder(const uint64_t* guids, uint32_t count)
        {
            if (!g_characters) return 0;
            const Into into;
            return g_characters->set_order(guids, count);
        }
        /// The most characters of a list, kStockLimit to kMost.
        inline int SetLimit(uint32_t most)
        {
            if (!g_characters) return 0;
            const Into into;
            return g_characters->set_limit(most);
        }
        /// kLookBytes bytes for every creation from now on, those of the bits of `mask`; 0: the stock creation's.
        inline int SetCreationLook(const uint8_t* look, uint32_t mask)
        {
            if (!g_characters) return 0;
            const Into into;
            return g_characters->set_creation_look(look, mask);
        }
        /// The client's own check; 0, with nothing written, before the first login to a realm.
        inline int CheckName(const char* name, uint32_t* code, const char** token)
        {
            if (!g_characters) return 0;
            const Into into;
            return g_characters->check_name(name, code, token);
        }
        /// Whether the client ends a connection that is being made.
        inline bool HasEnd()
        { return g_characters && g_characters->struct_size >= offsetof(ext_characters_api, end_connection) + sizeof g_characters->end_connection; }
        /// 1: the login and what came of it are ended, or will be at the next frame when the client is in the middle of its work. 0: none
        /// begun, in the world, a patch on its way.
        inline int EndConnection()
        {
            if (!HasEnd()) return 0;
            const Into into;
            return g_characters->end_connection();
        }
    }

    namespace variables
    {
        /// Where a setting is saved, why one changed, and the most of each, the same as the wxl.variables service's.
        constexpr uint32_t kMachine = 1, kAccount = 2, kCharacter = 3;
        constexpr uint32_t kSet = 1, kRead = 2, kEnded = 3;
        constexpr uint32_t kMost = 512, kNameMost = 63, kNameAndValueMost = 251;

        namespace detail
        {
            inline void (*g_changed)(const char* name, const char* value, uint32_t why) = nullptr;
            inline void (*g_any)(const char* name, const char* value)                   = nullptr;

            inline void OnAny(const char* name, const char* value)
            {
                const Back back;
                if (g_any) g_any(name, value);
            }
            inline void OnChanged(const char* name, const char* value, uint32_t why)
            {
                const Back back;
                if (g_changed) g_changed(name, value, why);
            }
        }

        /// It stays until the client ends. 0: declared otherwise, a name of the client's, too many, or not one at all.
        inline int Declare(const char* name, const char* value, uint32_t scope)
        {
            if (!g_variables) return 0;
            const Into into;
            return g_variables->declare(name, value, scope);
        }
        /// The length of the value of any setting of the client, and the value cut to `size` bytes.
        inline uint32_t Get(const char* name, char* out, uint32_t size)
        {
            if (!g_variables) return 0;
            const Into into;
            return g_variables->get(name, out, size);
        }
        /// 0: not declared, a value that cannot be one, one that is being told of, or before the file of the machine is read.
        inline int Set(const char* name, const char* value)
        {
            if (!g_variables) return 0;
            const Into into;
            return g_variables->set(name, value);
        }
        /// `fn` is told each change of a declared setting, inside the call that made it. Null: none.
        inline int SetChanged(void (*fn)(const char* name, const char* value, uint32_t why))
        {
            if (!g_variables) return 0;
            if (fn) detail::g_changed = fn;
            const Into into;
            return g_variables->set_changed(fn ? &detail::OnChanged : nullptr);
        }
        /// Whether the client tells the changes of every setting.
        inline bool HasAny()
        { return g_variables && g_variables->struct_size >= offsetof(ext_variables_api, set_any_changed) + sizeof g_variables->set_any_changed; }
        /// `fn` is told at the next frame each setting that has another value. Null: none, and what changed since is forgotten.
        inline int SetAnyChanged(void (*fn)(const char* name, const char* value))
        {
            if (!HasAny()) return 0;
            if (fn) detail::g_any = fn;
            const Into into;
            return g_variables->set_any_changed(fn ? &detail::OnAny : nullptr);
        }
    }

    namespace spells
    {
        /// The flags of an attack, and the most of each, the same as the wxl.spells service's.
        constexpr uint32_t kKeepAsked = 1, kShootMoving = 2, kShotsFirst = 4;
        constexpr uint32_t kToolsMost = 16, kTextRoom = 1024;

        namespace detail
        {
            inline void (*g_changed)() = nullptr;

            inline void OnChanged()
            {
                const Back back;
                if (g_changed) g_changed();
            }
        }

        /// The bytes written, whole letters; 0 with nothing written for none.
        inline uint32_t Description(uint32_t spell, char* out, uint32_t size)
        {
            if (!g_spells) return 0;
            const Into into;
            return g_spells->description(spell, out, size);
        }
        /// In place of those before. 0 also for a category there is not, as all are until the client has read its tables. Scripts may
        /// run inside.
        inline int SetHeldTools(const uint32_t* categories, uint32_t count)
        {
            if (!g_spells) return 0;
            const Into into;
            return g_spells->set_held_tools(categories, count);
        }
        /// 0: another value than now, while a fight holds the protected actions. Scripts may run inside.
        inline int SetReplacements(int on)
        {
            if (!g_spells) return 0;
            const Into into;
            return g_spells->set_replacements(on);
        }
        /// `spell` itself when nothing replaces it.
        inline uint32_t Replacement(uint32_t spell)
        {
            if (!g_spells) return 0;
            const Into into;
            return g_spells->replacement(spell);
        }
        /// `fn` is told that the replacements may have changed, by anything but SetReplacements. Null: none.
        inline int SetReplacementsChanged(void (*fn)())
        {
            if (!g_spells) return 0;
            if (fn) detail::g_changed = fn;
            const Into into;
            return g_spells->set_replacements_changed(fn ? &detail::OnChanged : nullptr);
        }
        /// 0, with nothing changed: a flag the client does not know, as kShotsFirst for one from before it.
        inline int SetAttackPolicy(uint32_t flags)
        {
            if (!g_spells) return 0;
            const Into into;
            return g_spells->set_attack_policy(flags);
        }
    }

    namespace items
    {
        /// What an answer says of the item, and the room for a line with its zero, the same as the wxl.items service's.
        constexpr uint32_t kAnswered = 1, kRefused = 2, kLineSize = 1024;

        using AnswerFn = int (*)(uint32_t id, uint32_t what, uint32_t flags, const uint8_t* tail, uint32_t size);
        using LineFn   = int (*)(uint32_t id, char* text, uint32_t size, uint32_t* argb);

        namespace detail
        {
            inline AnswerFn g_answer = nullptr;
            inline LineFn   g_line   = nullptr;

            inline int OnAnswer(uint32_t id, uint32_t what, uint32_t flags, const uint8_t* tail, uint32_t size)
            {
                const Back back;
                return g_answer ? g_answer(id, what, flags, tail, size) : 0;
            }
            inline int OnLine(uint32_t id, char* text, uint32_t size, uint32_t* argb)
            {
                const Back back;
                return g_line ? g_line(id, text, size, argb) : 0;
            }
        }

        /// `fn` is told each answer, `tail` for the call only, and answers 1 for an item to keep off the disk. Null: none.
        inline int SetAnswer(AnswerFn fn)
        {
            if (!g_items) return 0;
            if (fn) detail::g_answer = fn;
            const Into into;
            return g_items->set_answer(fn ? &detail::OnAnswer : nullptr);
        }
        /// One range, both ends in it, in place of the one before; 0, 0 for none.
        inline int SetVolatile(uint32_t first, uint32_t last)
        {
            if (!g_items) return 0;
            const Into into;
            return g_items->set_volatile(first, last);
        }
        /// `fn` is asked for a line, and answers 1 to add it. The client refuses its functions of the main thread meanwhile. Null: none.
        inline int SetNameLine(LineFn fn)
        {
            if (!g_items) return 0;
            if (fn) detail::g_line = fn;
            const Into into;
            return g_items->set_name_line(fn ? &detail::OnLine : nullptr);
        }
    }

    namespace sounds
    {
        /// The channels and the flag, the same as those of wxl.held-sounds; the most held by all, and the room for a path with its zero.
        constexpr uint32_t kMaster = 0, kEffects = 1, kMusic = 2, kAmbience = 3, kLoop = 1, kMost = 32, kLoopsMost = 8;
        constexpr size_t   kFileSize = 260;

        namespace detail
        {
            inline void (*g_ended)(uint64_t sound) = nullptr;
            inline void OnEnded(uint64_t sound)
            {
                const Back back;
                if (g_ended) g_ended(sound);
            }
        }

        /// Nothing of the scripts runs inside, nor in any of those below.
        inline int Play(const ext_sound* what, uint64_t* sound)
        {
            if (!g_sound) return 0;
            const Into into;
            return g_sound->play(what, sound);
        }
        inline int Stop(uint64_t sound, float fade)
        {
            if (!g_sound) return 0;
            const Into into;
            return g_sound->stop(sound, fade);
        }
        inline int Playing(uint64_t sound)
        {
            if (!g_sound) return 0;
            const Into into;
            return g_sound->playing(sound);
        }
        inline int SetVolume(uint64_t sound, float volume)
        {
            if (!g_sound) return 0;
            const Into into;
            return g_sound->set_volume(sound, volume);
        }
        /// `fn` is told each sound that is over, at the start of a frame. Null: none.
        inline int SetEnded(void (*fn)(uint64_t sound))
        {
            if (!g_sound) return 0;
            if (fn) detail::g_ended = fn;
            const Into into;
            return g_sound->set_ended(fn ? &detail::OnEnded : nullptr);
        }
    }

    namespace addons
    {
        /// The states and the reasons, the same as those of wxl.addons.
        constexpr uint32_t kUnknown = 0, kNotLoaded = 1, kLoading = 2, kLoaded = 3, kNoReason = 0, kMissing = 1, kIncompatible = 8;

        /// Who answers for the addons.
        struct Source
        {
            bool (*owns)(const char* name);
            uint32_t (*state)(const char* name);
            bool (*loadable)(const char* name, bool demand, uint32_t* reason, uint32_t* dependencyReason);
            bool (*load)(const char* name);
            const char* (*metadata)(const char* name, const char* key);
        };

        namespace detail
        {
            inline const Source* g_source = nullptr;

            inline int OnOwns(const char* name)
            {
                const Back back;
                return g_source && name && g_source->owns(name) ? 1 : 0;
            }
            inline int OnState(const char* name)
            {
                const Back back;
                return g_source && name ? static_cast<int>(g_source->state(name)) : 0;
            }
            inline int OnLoadable(const char* name, int demand, uint32_t* reason, uint32_t* dependencyReason)
            {
                const Back back;
                return g_source && name && g_source->loadable(name, demand != 0, reason, dependencyReason) ? 1 : 0;
            }
            inline int OnLoad(const char* name)
            {
                const Back back;
                return g_source && name && g_source->load(name) ? 1 : 0;
            }
            inline const char* OnMetadata(const char* name, const char* key)
            {
                const Back back;
                return g_source && name && key ? g_source->metadata(name, key) : nullptr;
            }
        }

        /// `source` answers from now on, and stays; null: nobody. 0: the client did not take it.
        inline int SetSource(const Source* source)
        {
            if (!g_addons) return 0;
            const ext_addon_source given{ sizeof given,          0, &detail::OnOwns, &detail::OnState, &detail::OnLoadable, &detail::OnLoad,
                                          &detail::OnMetadata };
            const Source* const    before = detail::g_source;
            if (source) detail::g_source = source;
            const Into into;
            const int  taken = g_addons->set_source(source ? &given : nullptr);
            detail::g_source = taken ? source : before;
            return taken;
        }
    }

    namespace hooks
    {
        /// What `find` and `attach` answer; the others are reasons.
        constexpr uint32_t kCan = 1, kNotNow = 10;

        inline uint32_t Find(const char* name, uint64_t signature)
        {
            if (!g_hooks) return kNotNow;
            const Into into;
            return g_hooks->find(name, signature);
        }
        inline bool Describe(const char* name, uint32_t which, ext_hook_function* out)
        {
            if (!g_hooks) return false;
            const Into into;
            return g_hooks->describe(name, which, out) != 0;
        }
        /// `next` is written before `mine` can be called, and again as long as the hook is on.
        inline uint32_t Attach(const char* who, const char* name, uint64_t signature, int32_t order, void (*mine)(void), void (**next)(void),
                               uint32_t* hook)
        {
            if (!g_hooks) return kNotNow;
            const Into into;
            return g_hooks->attach(who, name, signature, order, mine, next, hook);
        }
        /// False: the hook is still on, or there was none.
        inline bool Detach(uint32_t hook)
        {
            if (!g_hooks) return false;
            const Into into;
            return g_hooks->detach(hook) != 0;
        }
    }

    namespace stages
    {
        /// What is told, the flags and the bounds, the same as those of wxl.stages. It has no kGone: a model that left with its particles
        /// is no longer counted, nor what stood on it. An older client does not tell it.
        constexpr uint32_t kReady = 1, kNever = 2, kEnded = 3, kGone = 4, kHidden = 1, kBlend = 1, kOnce = 2, kLetEnd = 1,
                           kBackground = 1, kCharacter = 2;
        constexpr float    kFarthest = 100000, kSmallest = 0.0001f, kLargest = 1000;
        /// The most stages and the most models of all of them held at once, the longest time in ms a model without a number is still
        /// counted, and the room for a path with its zero.
        constexpr uint32_t kMost = 256, kModelsMost = 64, kLeaveMost = 30000;
        constexpr size_t   kFileSize = 260;

        namespace detail
        {
            inline void (*g_told)(uint64_t model, uint32_t what, int32_t keyBone) = nullptr;
            inline void OnTold(uint64_t model, uint32_t what, int32_t keyBone)
            {
                const Back back;
                if (g_told) g_told(model, what, keyBone);
            }
        }

        /// Nothing of the scripts runs inside, nor in any of those below.
        inline int Open(uint64_t frame, uint64_t* stage)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->open(frame, stage);
        }
        inline int Close(uint64_t stage)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->close(stage);
        }
        inline int SetCamera(uint64_t stage, const ext_stage_camera* camera)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->set_camera(stage, camera);
        }
        inline int Add(uint64_t stage, const ext_stage_model* what, uint64_t* model)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->add(stage, what, model);
        }
        inline int Place(uint64_t model, const ext_stage_place* place)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->place(model, place);
        }
        inline int Animate(uint64_t model, const ext_stage_animation* what)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->animate(model, what);
        }
        inline int Remove(uint64_t model, uint32_t flags)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->remove(model, flags);
        }
        /// `fn` is told what becomes of the models, at the start of a frame. Null: none.
        inline int SetTold(void (*fn)(uint64_t model, uint32_t what, int32_t keyBone))
        {
            if (!g_stages) return 0;
            if (fn) detail::g_told = fn;
            const Into into;
            return g_stages->set_told(fn ? &detail::OnTold : nullptr);
        }
        inline int Camera(uint64_t model, uint32_t index, ext_stage_camera* out)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->camera(model, index, out);
        }
        inline int Point(uint64_t model, uint32_t attachment, ext_stage_point* out)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->point(model, attachment, out);
        }
        inline int Sequence(uint64_t model, uint32_t animation, int32_t variation, uint32_t* ms)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->sequence(model, animation, variation, ms);
        }
        inline int HasBone(uint64_t model, uint32_t keyBone)
        {
            if (!g_stages) return 0;
            const Into into;
            return g_stages->has_bone(model, keyBone);
        }

        /// Whether the client gives its own models, and has a model wear other clothes.
        inline bool HasClientModels()
        { return g_stages && g_stages->struct_size >= offsetof(ext_stages_api, wear) + sizeof g_stages->wear; }
        inline int  ClientModel(uint64_t stage, uint32_t which, uint64_t* model)
        {
            if (!HasClientModels()) return 0;
            const Into into;
            return g_stages->client_model(stage, which, model);
        }
        inline int Wear(uint64_t model, const ext_stage_clothes* clothes)
        {
            if (!HasClientModels()) return 0;
            const Into into;
            return g_stages->wear(model, clothes);
        }

        inline bool HasBlur()
        { return g_stages && g_stages->struct_size >= offsetof(ext_stages_api, set_blur) + sizeof g_stages->set_blur; }
        inline int  SetBlur(uint64_t stage, const uint64_t* behind, uint32_t count, float strength)
        {
            if (!HasBlur()) return 0;
            const Into into;
            return g_stages->set_blur(stage, behind, count, strength);
        }
    }

    namespace amounts
    {
        /// The same as the wxl.amounts service's.
        constexpr uint32_t kKinds = 14, kShort = 1, kGrouped = 2, kSeparatorMost = 7;
        constexpr double   kFactorMost = 1e9;
        constexpr uint32_t kRead = 0, kFinished = 1, kNoSlot = 0xFFFFFFFFu;

        using TextFn   = int (*)(uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size);
        using PointsFn = int (*)(ext_effect_points* points);

        namespace detail
        {
            inline TextFn   g_text   = nullptr;
            inline PointsFn g_points = nullptr;

            inline int OnText(uint32_t enchantment, const char* name, int32_t value, char* out, uint32_t size)
            {
                const Back back;
                return g_text ? g_text(enchantment, name, value, out, size) : 0;
            }
            inline int OnPoints(ext_effect_points* points)
            {
                const Back back;
                return g_points ? g_points(points) : 0;
            }
        }

        /// The tooltips of the items are multiplied, and the names of enchantments asked: these came together.
        inline bool HasItems() { return g_amounts && g_amounts->struct_size >= offsetof(ext_amounts_api, set_effect_points); }
        inline bool HasPoints()
        {
            return g_amounts &&
                   g_amounts->struct_size >= offsetof(ext_amounts_api, set_effect_points) + sizeof g_amounts->set_effect_points;
        }

        /// In place of those before, all of it copied; null for the real numbers.
        inline int SetFactors(const ext_amount_factors* factors)
        {
            if (!g_amounts) return 0;
            const Into into;
            return g_amounts->set_factors(factors);
        }
        /// `fn` answers 1 for the name it wrote. The client refuses its functions of the main thread meanwhile. Null: none.
        inline int SetEnchantmentText(TextFn fn)
        {
            if (!HasItems()) return 0;
            if (fn) detail::g_text = fn;
            const Into into;
            return g_amounts->set_enchantment_text(fn ? &detail::OnText : nullptr);
        }
        /// `fn` answers 0 for the numbers as they came, 1 or 2 for those it changed. The rest as above.
        inline int SetEffectPoints(PointsFn fn)
        {
            if (!HasPoints()) return 0;
            if (fn) detail::g_points = fn;
            const Into into;
            return g_amounts->set_effect_points(fn ? &detail::OnPoints : nullptr);
        }
    }

    namespace drawing
    {
        // Main thread. The taint in place at the call decides for SetClip, SetLevel, SetLook and SetScale: none is set aside here, so
        // that a request of a script is judged as that script's.

        /// Whether the client can clip, order and level: these came together.
        inline bool HasOrder() { return g_drawing != nullptr; }
        inline bool HasPictures() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_turn); }
        inline bool HasTurns() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_masks); }
        inline bool HasMasks() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_effect); }
        inline bool HasEffects() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_own_drawing); }
        inline bool HasOwnDrawing() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_animation); }
        /// Both functions, the end of the second: a table that grows again changes nothing here.
        inline bool HasAnimations()
        {
            return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_group_end) + sizeof g_drawing->set_group_end;
        }
        inline bool HasText() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_text) + sizeof g_drawing->set_text; }
        inline bool HasLooks() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_look) + sizeof g_drawing->set_look; }
        inline bool HasScale() { return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_scale) + sizeof g_drawing->set_scale; }

        /// PlayFrom, and kAnimationHoldStart.
        inline bool HasStarts()
        {
            return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, play_from) + sizeof g_drawing->play_from;
        }

        inline bool HasCorners()
        {
            return g_drawing && g_drawing->struct_size >= offsetof(ext_drawing_api, set_corners) + sizeof g_drawing->set_corners;
        }

        /// Whether masks and effects would be drawn now. Not so at the start, nor ever without the files.
        inline bool ProgramReady()
        {
            if (!g_drawing) return false;
            const Into into;
            return (g_drawing->can() & kDrawingProgram) != 0;
        }
        /// Whether the client holds its protected frames now: a combat, as a script would be told.
        inline bool ProtectedHeld()
        {
            if (!g_drawing) return false;
            const Into into;
            return (g_drawing->can() & kDrawingHeld) != 0;
        }

        /// kClip* flags, 0 for the stock state.
        inline int SetClip(uint64_t frame, uint32_t flags)
        {
            if (!g_drawing) return kDrawRefused;
            const Into into;
            return g_drawing->set_clip(frame, flags);
        }
        /// kLevelFixed and kStrataFixed hold until the next call for this frame.
        inline int SetLevel(uint64_t frame, int32_t level, uint32_t flags)
        {
            if (!g_drawing) return kDrawRefused;
            const Into into;
            return g_drawing->set_level(frame, level, flags);
        }
        /// The flags of SetLevel alone, 0 for the ties of a stock frame: no level moves.
        inline int KeepLevel(uint64_t frame, uint32_t flags) { return SetLevel(frame, 0, flags | kLevelKeep); }
        /// Allowed at any time, whatever the taint; 0 is the stock state.
        inline int SetSubLevel(uint64_t region, int32_t subLevel)
        {
            if (!g_drawing) return kDrawRefused;
            const Into into;
            return g_drawing->set_sub_level(region, subLevel);
        }
        /// Null: the coordinates of the scripts. Allowed at any time, whatever the taint, as SetTurn.
        inline int SetPicture(uint64_t texture, const ext_drawing_picture* picture)
        {
            if (!HasPictures()) return kDrawRefused;
            const Into into;
            return g_drawing->set_picture(texture, picture);
        }
        /// Whole turns are the stock state.
        inline int SetTurn(uint64_t texture, float turns, float originX, float originY)
        {
            if (!HasTurns()) return kDrawRefused;
            const Into into;
            return g_drawing->set_turn(texture, turns, originX, originY);
        }
        /// In place of those the texture had; none is the stock state. Allowed at any time, as the two below.
        inline int SetMasks(uint64_t texture, const ext_drawing_mask* masks, uint32_t count)
        {
            if (!HasMasks()) return kDrawRefused;
            const Into into;
            return g_drawing->set_masks(texture, masks, count);
        }
        /// Null is the stock state.
        inline int SetEffect(uint64_t texture, const ext_drawing_effect* effect)
        {
            if (!HasEffects()) return kDrawRefused;
            const Into into;
            return g_drawing->set_effect(texture, effect);
        }
        /// For a cooldown or a status bar; true is the stock state.
        inline int SetOwnDrawing(uint64_t frame, bool on)
        {
            if (!HasOwnDrawing()) return kDrawRefused;
            const Into into;
            return g_drawing->set_own_drawing(frame, on ? 1 : 0);
        }
        /// Null: what its class does. Allowed at any time, whatever the taint, also while the group plays; as the one below.
        inline int SetAnimation(uint64_t animation, const ext_drawing_animation* change)
        {
            if (!HasAnimations()) return kDrawRefused;
            const Into into;
            return g_drawing->set_animation(animation, change);
        }
        /// kGroup* flags, 0 for the stock end. A client from before kGroupKeepFrames refuses it and leaves the group as it was.
        inline int SetGroupEnd(uint64_t group, uint32_t flags)
        {
            if (!HasAnimations()) return kDrawRefused;
            const Into into;
            return g_drawing->set_group_end(group, flags);
        }
        /// Null is the stock state. Allowed at any time, whatever the taint.
        inline int SetText(uint64_t string, const ext_drawing_text* text)
        {
            if (!HasText()) return kDrawRefused;
            const Into into;
            return g_drawing->set_text(string, text);
        }
        /// kLook* flags, in place of all those before; 0 is the stock state. The taint decides when kLookFlat would change.
        inline int SetLook(uint64_t widget, uint32_t flags)
        {
            if (!HasLooks()) return kDrawRefused;
            const Into into;
            return g_drawing->set_look(widget, flags);
        }
        /// 1 is the stock state.
        inline int SetScale(uint64_t region, float scale)
        {
            if (!HasScale()) return kDrawRefused;
            const Into into;
            return g_drawing->set_scale(region, scale);
        }
        /// Play of a script, `seconds` after the start: OnPlay runs inside. Never blocked, and nothing of it is kept.
        inline int PlayFrom(uint64_t group, float seconds)
        {
            if (!HasStarts()) return kDrawRefused;
            const Into into;
            return g_drawing->play_from(group, seconds);
        }
        /// Eight numbers, x then y; null is the stock state.
        inline int SetCorners(uint64_t texture, const float* offsets)
        {
            if (!HasCorners()) return kDrawRefused;
            const Into into;
            return g_drawing->set_corners(texture, offsets);
        }
    }
}
