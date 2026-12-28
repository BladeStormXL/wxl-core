<div align="center">

<img src="assets/banner.svg" alt="WarcraftXL" width="100%">

[![License](https://img.shields.io/badge/license-GPLv3-d49a45?style=flat-square&labelColor=0a0a0a)](LICENSE)
[![Client](https://img.shields.io/badge/client-3.3.5a%20·%2012340-c9ccd1?style=flat-square&labelColor=0a0a0a)](#build-and-test)
[![SDK](https://img.shields.io/badge/SDK-1.2-d49a45?style=flat-square&labelColor=0a0a0a)](https://github.com/WarcraftXL/wxl-sdk)
[![Platform](https://img.shields.io/badge/platform-Win32-c9ccd1?style=flat-square&labelColor=0a0a0a)](#build-and-test)

</div>

# WarcraftXL core

WarcraftXL core is the runtime (`WarcraftXL.dll`) that the 3.3.5a client loads to run extensions, and the patcher (`wxl-patcher.exe`) that makes it load it.

## Build and test

With clang for mingw-w64 (llvm-mingw) and Ninja, from Linux (tests under wine) or from Git for Windows bash:

```sh
./build.sh [--sdk ../wxl-sdk] [--client <client>] [--test] [--autopatch]
```

The part of the core that holds no client address (the log, the event bus, the guard, the loader, the services, the
settings) is a static library, `wxl-core-common`. `./build.sh --arch x64 --test` builds it with
`WarcraftXL64.dll`, the core for a 64-bit client that loads that DLL by itself and gives it its tables (`src/host`): the
extensions load at the same stages and get the services that stand on those tables, `OnUpdate`, `OnWorldEnter` and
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
folder of the archives, and `wxl.script` tells the frame under the mouse, the size of a tooltip before its layout and the
widgets that have ended, and gives the login screens tooltips, and shows a creature in a model frame, with the clothes
and the face an extension gives it, holds its animation, keeps it while it is hidden and says when it can be drawn, tells the
buttons of the mouse, and takes script types of the extensions, and
`wxl.characters` tells the list of characters and the server's answers, takes an order, a limit and the look of a new character, and
ends a login or a connection that is being made.
`wxl.variables` keeps settings among the client's own, for the machine, the account or the character, and tells the changes of any.
`wxl.spells` gives the text of a spell, lets the player hold tools without an item and auras replace spells, and says what the
client does by itself in a fight at range.
`wxl.items` tells the answers of the server about items, keeps some of them off the disk, and adds a line under the name of one.
`wxl.held-sounds` starts sounds that an extension holds: their volume, loop, fades and end, under the settings of the player, with the
places shared by all.
`wxl.addons` has the client leave out the addons that an extension loads by itself, and answer for them all the same to scripts and to
the addons of the player.
`wxl.stages` puts several models in one frame, seen by one camera: their places, on one another too, their animations and what a model
knows of itself, with the places shared by all. The screen where a character is made is one too, with the background and the
character the client has there.
`wxl.amounts` multiplies the numbers the client shows by a factor for each kind, and lets an extension write the names of enchantments
and change the points in the texts of spells.
The hooks, the patches and
everything under `src/client` stay the 32-bit client's.

Documentation: wxl_docs/core

## Support

Sponsoring is optional.

<p align="center">
  <a href="https://github.com/sponsors/iThorgrim"><img src="assets/sponsor.svg" alt="Sponsor iThorgrim on GitHub" height="56"></a>
</p>
