<div align="center">

<img src="assets/banner.svg" alt="WarcraftXL" width="100%">

[![License](https://img.shields.io/badge/license-GPLv3-d49a45?style=flat-square&labelColor=0a0a0a)](LICENSE)
[![Client](https://img.shields.io/badge/client-3.3.5a%20·%2012340-c9ccd1?style=flat-square&labelColor=0a0a0a)](#build-and-test)
[![SDK](https://img.shields.io/badge/SDK-1.2-d49a45?style=flat-square&labelColor=0a0a0a)](https://github.com/WarcraftXL/wxl-sdk)
[![Platform](https://img.shields.io/badge/platform-Win64-c9ccd1?style=flat-square&labelColor=0a0a0a)](#build-and-test)

</div>

# WarcraftXL core

WarcraftXL core is the runtime (`WarcraftXL64.dll`) that a 64-bit client of the 3.3.5a game loads to run extensions. The client loads
the DLL by itself and gives it its tables (`src/host`); no code of the client is changed.

## Build and test

With clang for mingw-w64 (llvm-mingw) and Ninja, from Linux (tests under wine) or from Git for Windows bash:

```sh
./build.sh [--sdk ../wxl-sdk] [--test]
```

The DLL is in `build`. The log, the event bus, the guard, the loader, the services and the settings are a static library,
`wxl-core-common`, which another host may link by itself. Over the tables of the client, the
extensions load at three stages of its start, know its language (`wxl::ClientLanguage()`), and get the services that stand on those tables, `OnUpdate`, `OnWorldEnter` and
`OnWorldLeave`, through `wxl.ecs` a table each of the client's world of entities, and through `wxl.storage` redirects
and providers of the files the client opens, without transforms, through `wxl.progress` the progress window of
the client, through `wxl.xml` the words of the interface files, when the client tells each level it loads, and the files
themselves before they are loaded, when it tells each one it reads, through `wxl.character-look` the retail choices of
the characters when the client draws them, through `wxl.dbc` the rows of the game's own tables, when the client gives
them, and through `wxl.drawing` what the client can draw for the interface beside its own methods, when it can: frames that
cut what they hold, levels, an order inside a layer, borders of a texture that do not stretch, textures that are turned,
masks and sweeps where the player has the newer files they need, animations of another piece than the one their group is
on, a group of animations played from its middle, texts of so many lines, frames drawn as one piece, a scale of a texture,
its corners moved.
When the client can, `wxl.interface` loads files of the interface and tells the end of the login screens, `wxl.files` lists a
folder of the archives and tells the number of a file, and `wxl.script` tells the frame under the mouse, the size of a tooltip before its layout and the
widgets that have ended, and gives the login screens tooltips, and shows a creature in a model frame, with the clothes
and the face an extension gives it, holds its animation, keeps it while it is hidden and says when it can be drawn, tells the
buttons of the mouse, and takes script types of the extensions, and
`wxl.characters` tells the list of characters and the server's answers, takes an order, a limit and the look of a new character, and
ends a login or a connection that is being made.
`wxl.variables` keeps settings among the client's own, for the machine, the account or the character, and tells the changes of any.
`wxl.spells` gives the text of a spell, lets the player hold tools without an item and auras replace spells, and says what the
client does by itself in a fight at range.
`wxl.given-spells` gives the client whole spells, in the place of those of its own table or beside them, once at its start.
`wxl.items` tells the answers of the server about items, keeps some of them off the disk, and adds a line under the name of one.
`wxl.held-sounds` starts sounds that an extension holds: their volume, loop, fades and end, under the settings of the player, with the
places shared by all.
`wxl.addons` has the client leave out the addons that an extension loads by itself, and answer for them all the same to scripts and to
the addons of the player.
`wxl.stages` puts several models in one frame, seen by one camera: their places, on one another too, their animations and what a model
knows of itself, with the places shared by all, and those an extension names blurred behind the others. The screen where a character is
made is one too, with the background and the character the client has there.
`wxl.amounts` multiplies the numbers the client shows by a factor for each kind, and lets an extension write the names of enchantments
and change the points in the texts of spells.
`wxl.hooks` puts a function of an extension in the place of one of the client, by its name, when the extension's `wxl.json` has
`"permissions": { "low_level": true }`. The client has the places for it and says which functions can be hooked. The core gives it a small piece of code of its
own for each hook, which goes on to the extension's: so an extension that is disabled is shut out at once, on any thread. When the client
closes, the hooks of all the extensions are taken away before the first of them stops, and the calls that still run are waited for, a
second at most. A thread that may still be in one then may go on into any extension: no DLL is freed, and each stops all the same, by its
`WXL_Stop`. The log has an error for the one the thread may be in, and one for each that has no `WXL_Stop`, built with an SDK before it: that
one stays in memory too, and is not told to stop.

## The log

The type of the build says which lines the core has: all of them in Debug; the errors alone in Release and in every type that
defines `NDEBUG`. `-DWXL_LOG_VERBOSE=ON` or `OFF` says otherwise, for the core as for an extension (see the SDK's README).

- With every line, the core writes `Logs\wxl-core64.log`, the lines of the extensions and those of the client's tables of entities in it.
- With the errors alone it writes no file: its errors and those of the extensions go to the client's own log, with one line at the
  start for the core and one for each extension that loads, its name and version. What an extension logs below an error is dropped,
  also when that extension was built with every line. An error the client cannot take (its table is not open yet or closed already, or
  has no log) opens `Logs\wxl-core64.log`, which is not made otherwise.
- `WXL_LOG_LEVEL` chooses among the lines a build has. It does not bring back those that were not compiled. At `warn` or above the lines
  that name the core and each extension are not written either: a crash report, which shows the last lines of the client's log, then has no
  list of the extensions.
- A script error of an extension's handler is an error, said once until that handler goes well again. A long error is several lines of the
  client's log, each with the name of the extension.

Documentation: wxl_docs/core

## Support

Sponsoring is optional.

<p align="center">
  <a href="https://github.com/sponsors/iThorgrim"><img src="assets/sponsor.svg" alt="Sponsor iThorgrim on GitHub" height="56"></a>
</p>
