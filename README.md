# The Temple of Elemental Evil on Apple Silicon

An unofficial native Mac build of *The Temple of Elemental Evil* (the 2025 GOG release, with
Circle of Eight content). No Windows, Wine, CrossOver or Rosetta.

**You need your own GOG copy of the game.** The download contains no game data and will not run
without it.

**[Download the latest release](../../releases/latest)**

![A party on the road](screenshots/party.png)

| | |
|---|---|
| ![Main menu](screenshots/main-menu.png) | ![Co8 equipment shop](screenshots/shop.png) |
| ![Dialogue](screenshots/dialogue.png) | ![Inventory](screenshots/inventory.png) |

## Status

Early, version 0.1.1. The game starts, plays its videos and sound, and saves and loads. It has
not been played from start to finish. **Save often.**

## What you need

- A Mac with Apple Silicon.
- macOS 26 or 27. Tested on 27 only.
- 5 GB of free disk space.
- The GOG **offline installer**, version **1.11 (build 87639)**. Keep both files in the same folder:
  - `setup_the_temple_of_elemental_evil_(2025)_1.11_(87639).exe`
  - `setup_the_temple_of_elemental_evil_(2025)_1.11_(87639)-1.bin`

Steam copies, other GOG versions, the vanilla module and other mods are not supported.

## Install

1. Download `ToEE-Co8-0.1.1-macos-arm64.zip` from
   [Releases](../../releases/latest) and unzip it.
2. Move `ToEE Co8.app` to Applications and open it.
3. macOS says **"ToEE Co8" Not Opened**, because the app has no Apple Developer ID signature.
   Click **Done**. Do not click the highlighted **Move to Bin** (or Move to Trash) button: it
   deletes the app.
4. Open **System Settings > Privacy & Security**, scroll down to the message about "ToEE Co8",
   click **Open Anyway** and confirm.
5. Drag the GOG `.exe` onto the setup window, or click **Choose**. Setup unpacks and checks your
   game files, then starts the game.

After that, open it like any other app.

To check your download, compare the output of this with the `.sha256` file in the release:

    shasum -a 256 ToEE-Co8-0.1.1-macos-arm64.zip

## Playing

- The game starts in full screen. Move the pointer to the top of the screen for the
  **Resolution** menu. Changing it restarts the game, so save first.
- Cmd-F switches full screen. Cmd-Q quits.

## Differences from the Windows release

The Windows release ships some Circle of Eight features switched off. This build turns them on.
Two lines in `~/Library/Application Support/ToEE Co8/settings.conf` control them:

    SHOP_START=1     # new games start in the Co8 equipment shop
    CO8_EXTRAS=1     # New Content after the Temple, high-level spells, level cap 20

Set both to `0` and restart to play as the Windows release does.

## Known gaps

- Long sessions are not proven. One early test run stopped in the graphics layer after about
  35,000 frames; the cause has not been found.
- Play above level 10, and the Verbobonc story after the Temple, are untested. Eleven of the
  Verbobonc maps in the game's files are empty.
- The Resolution entry in the game's own Options screen shows "(null)". Use the menu bar instead.
- Keyboard layouts other than US may not map every key.
- Loud scenes may clip slightly.

## Where things are kept

| What | Where |
|---|---|
| Game files (2.2 GB) | `~/Library/Application Support/ToEE Co8/game` |
| Saves and game settings | `~/Library/Application Support/ToEE Co8/save` |
| App settings | `~/Library/Application Support/ToEE Co8/settings.conf` |
| Log of the last run | `~/Library/Logs/ToEE Co8/game.log` |

To update, replace the app; saves are kept. To uninstall, delete the app and the two `ToEE Co8`
folders above (this deletes your saves).

## Reporting a problem

Open an issue with your macOS version, Mac model and `game.log`. The log includes folder paths
with your user name, so remove those first if you prefer.

## How it works, and what is in the download

This is a static recompilation. The game's 32-bit Windows program was translated ahead of time to
arm64 code and joined to new Mac code for graphics (Metal), sound, text, input and windows.

- **Included:** the recompiled program, which is derived from the game's own executable code; the
  new Mac code; and the open-source components in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- **Not included:** the game's artwork, sound, music, videos, maps, scripts, or original program
  files. Setup takes those from your own copy.

The app is built on [MacRecomp](https://github.com/itsdunintime104/MacRecomp) by itsdunintime104
(GPL-3.0), who is not involved in this port. The MacRecomp source used in the app, with the changes
made to it, is in [macrecomp-source/](macrecomp-source/). The rest of the port's source is not
published here.

## Legal

Unofficial fan project, free of charge. Not affiliated with, endorsed by or supported by the
game's publishers, developers or rights holders, GOG, Circle of Eight or the Temple+ project.
*The Temple of Elemental Evil* and *Dungeons & Dragons* are trademarks of their owners. The game,
and the artwork visible in the screenshots, belong to their rights holders.

Rights holders with a concern can open an issue here.

Provided as is, without warranty. Licences: [LICENSING.md](LICENSING.md).

## Thanks

Troika Games for the original, the Circle of Eight and Temple+ teams for years of work keeping it
alive, and itsdunintime104 for MacRecomp, which made this port possible. Please [buy the game](https://www.gog.com/).
