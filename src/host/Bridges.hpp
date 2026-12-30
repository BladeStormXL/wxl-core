// SPDX-License-Identifier: GPL-3.0-or-later
// The core's services over a 64-bit client's tables (ClientTables.hpp). Each publishes its service and answers
// true, or publishes nothing and answers false when the client lacks a table it stands on.

#pragma once

namespace wxl::host
{
    /// wxl.lua: over the "lua" and "interface" tables.
    bool PublishLua();
    /// wxl.interface: over the "interface" and "lua" tables.
    bool PublishInterface();
    /// The script functions of the settings sets, WXL_Command and /wxl: over the "lua" and "interface" tables.
    /// After PublishLua, before the first extension loads.
    bool PublishSettingsFunctions();
    /// A global script function of the core's own, called through the contained dispatch of wxl.lua.
    bool AddScriptFunction(const char* name, int (*fn)(void* state));
    /// wxl.script: over the "lua" and "interface" tables, and "widgets" when the client has it.
    bool PublishScript();
    /// wxl.lua-values: over the "lua" table.
    bool PublishLuaValues();
    /// wxl.xml: over the "xml", "lua", "interface" and "widgets" tables. After PublishInterface.
    bool PublishXml();
    /// The files of a glue or of a game interface are about to be read, in a new script state: what waited for the one
    /// before is dropped, and the core's own script functions for the words are made, before any addon runs.
    void XmlInterfaceBegins();
    /// `fn` is told each file of the interface once read, a script before it is compiled and an XML once parsed; null: none. False for a
    /// client without the "xml" table, which tells none.
    bool WatchFiles(void (*fn)(const char* file));
    /// wxl.net: over the "net" table.
    bool PublishNet();
    /// wxl.files: over the "files" table.
    bool PublishFiles();
    /// wxl.storage, redirects and providers: over the "files" table. Before the first extension loads.
    bool PublishStorage();
    /// Takes the host's resolver and provider back from the client, which answers once no thread is inside either:
    /// before the first extension's DLL is freed. Nothing is registered from here on.
    void WithdrawStorage();

    /// wxl.progress: over the "progress" table. Its functions answer on any thread.
    bool PublishProgress();
    /// Closes the windows still open, those no extension owns included; none is opened from here on. After the
    /// extensions are unloaded, before the client's tables are let go.
    void WithdrawProgress();

    /// wxl.character-look: over the "looks" table. Before the first extension loads: of two services of one name and
    /// version, the one published first is the one found.
    bool PublishLooks();
    /// The client tells no look any more, and the service answers 0 from here on. After the extensions are unloaded,
    /// before the client's tables are let go: the lists still set go with those.
    void WithdrawLooks();

    /// wxl.dbc: over the "rows" table. Its functions answer on any thread.
    bool PublishDbc();

    /// wxl.given-spells: over the last functions of the "rows" table. After PublishInterface.
    bool PublishGivenSpells();
    /// Nobody is called any more, and every call is refused from here on; the spells that were given stay.
    void WithdrawGivenSpells();

    /// wxl.drawing: over the "drawing", "widgets" and "interface" tables. After PublishInterface.
    bool PublishDrawing();
    /// The files of an interface, the game's or that of the login screens, are about to be read: what was set on the
    /// widgets of the one before went with them.
    void DrawingInterfaceBegins();
    /// Once in a frame, outside of any script: the stock state of what the extensions that ended had set.
    void DrawingFrame();
    /// Every request is refused from here on. What is still set goes with the client's tables.
    void WithdrawDrawing();

    /// wxl.characters: over the "characters" table. After PublishInterface.
    bool PublishCharacters();
    /// Once in a frame, outside of any call of the client: what the extensions that ended had it told or changed.
    void CharactersFrame();
    /// The client tells nothing more and every call is refused from here on; the order and the limit stay.
    void WithdrawCharacters();

    /// wxl.variables: over the "variables" table. After PublishInterface.
    bool PublishVariables();
    /// Once in a frame, outside of any call of the client: its function is taken back when nobody listens any more.
    void VariablesFrame();
    /// The client tells nothing more and every call is refused from here on; the settings stay, and are saved.
    void WithdrawVariables();

    /// wxl.spells: over the "spells" table. After PublishInterface.
    bool PublishSpells();
    /// Once in a frame, outside of any call of the client: it is brought to what the extensions that are left ask.
    void SpellsFrame();
    /// Everything asked is taken back, and every call is refused from here on.
    void WithdrawSpells();

    /// wxl.items: over the "items" table. After PublishInterface.
    bool PublishItems();
    /// Once in a frame, outside of any call of the client: it is brought to what the extensions that are left ask.
    void ItemsFrame();
    /// The client tells and asks nothing more, its range is empty, and every call is refused from here on.
    void WithdrawItems();

    /// wxl.amounts: over the "amounts" table. After PublishInterface.
    bool PublishAmounts();
    /// Once in a frame, outside of any call of the client: what nobody holds any more is taken back from it.
    void AmountsFrame();
    /// The client shows the real numbers and asks nothing more, and every call is refused from here on.
    void WithdrawAmounts();

    /// wxl.held-sounds: over the "sound" table. After PublishInterface.
    bool PublishSounds();
    /// Before the first file of an interface: the client has stopped every sound of the one before.
    void SoundsInterfaceBegins();
    /// Once in a frame, outside of any call of the client: the sounds of the extensions that ended are stopped.
    void SoundsFrame();
    /// The sounds go with this DLL, and every call is refused from here on.
    void WithdrawSounds();

    /// wxl.addons: over the "addons" table. After PublishInterface.
    bool PublishAddons();
    /// Once in a frame, outside of any call of the client: the source is taken back when there is no addon left.
    void AddonsFrame();
    /// No name is known from here on, and every call is refused.
    void WithdrawAddons();

    /// wxl.hooks: over the "hooks" table. Before the first extension loads.
    bool PublishHooks();
    /// Once in a frame, outside of any call of the client: the hooks that were given back where the client could not be told go from it.
    void HooksFrame();
    /// Every call is refused from here on. After the extensions are unloaded: those still on go on without them.
    void WithdrawHooks();

    /// wxl.stages: over the "stages" table. After PublishInterface.
    bool PublishStages();
    /// Before the first file of an interface: the client has ended every stage of the one before.
    void StagesInterfaceBegins();
    /// Once in a frame, outside of any call of the client: the stages of the extensions that ended are closed.
    void StagesFrame();
    /// The stages go with this DLL, and every call is refused from here on.
    void WithdrawStages();

    /// wxl.ecs: a table of the client's world of entities for each extension that asks, and the guard around every
    /// call the client makes into one. Before the first extension loads.
    bool PublishEcs();
    /// No table is opened from here on; those of the extensions are closed by then, each with its owner.
    void WithdrawEcs();
    /// The host stops: the client calls its tables by itself again, and no fault is asked about.
    void ReleaseEcs();

    /// OnWorldEnter and OnWorldLeave: over a table of the host's own in the client's world of entities, opened here.
    bool WatchWorld();

    /// The archives are open: wxl.files answers from here on.
    void ArchivesOpen();

    /// The client is closing or stops: OnWorldLeave when a world was entered and not left, while the extensions are
    /// loaded and every service answers. Neither event is raised from here on.
    void LeaveWorld();
    /// Closes the host's own table.
    void WithdrawWorld();

    /// Before the client's tables are let go: takes back every function given to them but the registered script
    /// functions, which answer nothing from then on, and has each service answer that it is not available.
    void WithdrawInterface();
    void WithdrawLuaValues();
    void WithdrawScript();
    /// Gives the element and the done function back: no word runs from here on.
    void WithdrawXml();
    /// Once in a frame: the extensions hear the end of the script objects and of the widgets that ended since the last one.
    void ScriptFrame();
    /// The files of an interface, the game's or that of the login screens, are about to be read: the ends of the widgets of the
    /// one before are told first.
    void ScriptInterfaceBegins();
    void WithdrawNet();
    /// wxl.files answers WXL_E_NOT_FOUND from here on.
    void ArchivesClosed();
}
