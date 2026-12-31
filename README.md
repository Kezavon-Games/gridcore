# gridcore

Play **Into the Breach** on the Miyoo Mini, from your own copy of the game. Unofficial, and nothing of the game is included.

You need the PC version: [Steam](https://store.steampowered.com/app/590380/Into_the_Breach/), [GOG](https://www.gog.com/en/game/into_the_breach) or [Epic Games](https://store.epicgames.com/en-US/p/into-the-breach).

**Open beta:** your feedback decides what comes next. [Tell me what you think](https://github.com/Kezavon-Games/gridcore/issues/new/choose), even if it is only "works on my Mini Plus".

## Install

1. On the Miyoo: Apps, Package Manager, switch on **Ports Collection**.
2. Unzip the [download](https://github.com/Kezavon-Games/gridcore/releases) and copy its `Roms` folder to the memory card.
   **On a Mac, never choose "Replace": it deletes your games.** Copy what is inside the folders instead.
3. Copy your game's folder (the one with `Breach.exe`) into `Roms/PORTS/Games/gridcore/`.
4. In Ports, start `~Import ports`, then **Into The Breach**. The first start takes about 6 minutes.

You need game version 1.2 or newer and about 1.2 GB free on the card. Do not share the `pack` folder it makes: it holds the game's art and sounds.

## Devices

| Device | State |
|---|---|
| Miyoo Mini, 752 x 560 screen | Tested (RedOnion 4.6.1) |
| Other Miyoo Mini, Mini Plus | Should work, not tested |
| GKD Pixel 2 (ROCKNIX) | In work |

## License

[GPL-3.0](LICENSE), for our code only. Includes Lua (`third_party/lua-5.1.5/COPYRIGHT`), stb (`third_party/stb`) and two tables from libvorbis (`install/LICENSE-libvorbis.txt`).

Not made or supported by Subset Games. Into the Breach is a trademark of its owner.
