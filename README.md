<div align="center">

<img src="art/banner.png" alt="GBA Duo: play GBA, GBC and GB games with a companion on the bottom screen of the AYN Thor" width="100%">

<h3>Play on the top screen. Your game's stats, guides and more on the bottom one.</h3>

<p>
  <a href="https://github.com/khumam/gba-duo/releases/latest"><img src="https://img.shields.io/github/v/release/khumam/gba-duo?label=release&color=6c4ab6" alt="Latest GBADuo release"></a>
  <a href="https://github.com/khumam/gba-duo/releases"><img src="https://img.shields.io/github/downloads/khumam/gba-duo/total?label=downloads&color=e3a008" alt="Total downloads"></a>
</p>

<p>
  <strong><a href="https://github.com/khumam/gba-duo/releases/latest">Download</a></strong>
  · <strong><a href="#linux-handhelds">Linux handhelds</a></strong>
  · <strong><a href="#features">Features</a></strong>
  · <strong><a href="#companion-packs">Companion packs</a></strong>
  · <strong><a href="#make-your-own-pack">Make your own pack</a></strong>
  · <strong><a href="https://github.com/khumam/gba-duo/issues">Report a problem</a></strong>
</p>

</div>

GBADuo is a Game Boy Advance, Game Boy Color and Game Boy player for dual-screen
Android handhelds. The game runs on the screen you open it on (usually the top
one), and the other screen is a **companion**: a screen built from a pack that reads your game's memory as you
play and shows what matters, like your party and bag in Pokémon FireRed or your
rucksack and friendships in Harvest Moon. Packs can also draw the game's own world:
the live map in Metroid and Golden Sun, and a **Wide view** that fills the sides of
the picture with more of the map. Packs are plain files (a layout, CSS and a Lua
script), so anyone can build one for their favorite game.

## Devices

| Device             | Status                                                                   |
| ------------------ | ------------------------------------------------------------------------ |
| AYN Thor           | Tested, made for it                                                      |
| Retroid Pocked Duo | Tested                                                                   |
| Others             | Should run on any dual-screen Android 11+ device (arm64), not yet tested |

On Android, open GBADuo on either screen. The game plays there and the companion
uses the other one. The experimental [Linux handheld build](#linux-handhelds)
lets you switch between the game and companion on a single screen.

## Install

### Android

1. Download `gbaduo-<version>.apk` from the
   [latest release](https://github.com/khumam/gba-duo/releases/latest) on the device.
2. Open it. If Android asks, allow your browser or file manager to install apps.
3. Open GBADuo and tap **+** to add a ROM folder. Every `.gba`, `.gbc` and `.gb`
   file in it shows up in your library. You can add more folders, or remove
   one, under **ROM folders**; removing a folder never deletes its files.

**No games are included.** Use your own legally dumped ROMs.

<details>
<summary><strong>Updates</strong></summary>

Open **Settings > About > Check for updates**. If a newer release exists, tap
**Download and install**; Android may ask you once to allow GBADuo to install
apps. It installs over the old version, so your saves stay. GBADuo only checks
when you tap the button. You can also grab the APK from the
[releases page](https://github.com/khumam/gba-duo/releases) yourself.

</details>

### Linux handhelds

The first target is the **TrimUI Brick**. The packages have been tested on
Linux ARM64 with virtual display and audio drivers. Physical Brick testing is
still pending.

1. Choose the ZIP for your firmware below. If you're building from source,
   follow the [handheld build guide](linux/handheld/README.md#rebuild) and
   look in the build directory's `dist/` folder.
2. Back up your saves. Extract the **contents** of the ZIP directly into the
   destination below, preserving the folder structure. On NextUI and NXRedux,
   keep both `Tools` and `Emus`.
3. Copy your own `.gba`, `.gbc` or `.gb` files into the suggested ROM folder.
   All paths in the table start at the SD card root.

| Firmware | ZIP | Extract into | Suggested ROM folder | Launch from |
| --- | --- | --- | --- | --- |
| NextUI / NXRedux | `GBADuo-NextUI-NXRedux-aarch64.zip` | SD root | `Roms/GBADuo (GBAD)/` | **Tools → GBADuo** or select a ROM directly |
| CrossMix | `GBADuo-CrossMix-aarch64.zip` | SD root | `Apps/GBADuo/roms/` | **Apps → GBADuo** |
| PortMaster | `GBADuo-PortMaster-aarch64.zip` | Firmware's `ports/` folder | `ports/gbaduo/roms/` | **Ports → GBADuo** |

Safely eject the card, insert it into the handheld and launch GBADuo. The
Shelf scans for games on first launch. If a game is missing, press **Start**
and open **ROM folders** to add its folder.

**Companion Packs** are optional. On the default TrimUI layout, highlight a
game on the Shelf and press **Y** to choose a pack. During play, open
**Menu → Companion screen**. Press **Menu** again to return to the game.

**Saves, settings, installed packs and `launch.log`** are stored in
`Saves/GBADuo/` on TrimUI and `ports/gbaduo/data/` on PortMaster. Keep this
folder when updating. See the [handheld guide](linux/handheld/README.md)
for firmware requirements, controller mappings and suspend support.

## Features

### The companion (bottom screen)

- **Packs per game** - tap **⋮** next to a game in your library to choose its
  companion pack. Each game remembers its own pack.
- **Get packs in the app** - **⋮ > Companion pack > Get from the web…** lists the
  packs for that game, installs the one you pick and flags updates. Or use
  **Import pack…** to add one from a `.zip`.
- **Live** - the pack's Lua script reads the game's memory several times a second,
  so the screen follows along as you play.
- **Touch** - tabs, buttons and pages you can tap through; the controller keeps
  driving the game whichever screen has focus.
- **Android controller** - open **Quick menu → Companion screen** to pause
  gameplay. On single- and dual-screen devices, you can also assign **Toggle
  Companion Focus** under **Settings → Controller → Hotkeys**. It starts unassigned.
  Press your button or combination once to control the pack and again to resume play.
  If a single button takes over a pack control, **Select** replaces it while paused.
  For example, with **X** assigned, use **Select** to delete or pick up an item.
  Use the D-pad to highlight a control, **A** to select it and **B**
  to go back. In a text field, use **A** to type, **Y** to change case, **X**
  to delete, **L1** for a space and **Start** to submit.
  On a draggable item, press **X** to pick it up, move to a destination and
  press **A** to drop or **B** to cancel. Use **L1/R1** to scroll up/down or
  zoom out/in on a map. Press **Y** to pan with the D-pad and **B** to stop panning.
- **Pages that open by themselves** - a pack can switch pages when something happens
  in the game, like FireRed's battle page opening when a battle starts and closing
  when it ends.
- **Live maps** - packs can draw the game's map straight from memory: your explored
  map in Metroid, the world in The Minish Cap, the area around you in Golden Sun.

### Wide view

The GBA picture is 240x160, so on a wide screen it leaves black bars. **Wide view**
paints the game's world there instead, built from the game's own map and tiles, so it
scrolls with you. Turn it on with the **WIDE** button on the companion screen (it is a
per-game setting). Tap it again for **XL**: the game shrinks to the middle of the screen and
the world fills all four sides, top and bottom too, so the whole screen is map.

- Works with Pokémon FireRed and LeafGreen (app 0.1.9), The Minish Cap (0.1.10) and
  Golden Sun (0.1.11), using the matching packs.
- It paints the map only. Characters and NPCs appear as they walk onto the real picture.
- If the app's picture doesn't match what the game draws (another ROM version, a
  screen fade), the margins hide themselves instead of showing garbage.
- Tested on US ROMs and on the AYN Thor only.

### The player (top screen)

- **Save states** - 9 slots per game, each showing when it was saved.
- **In-game saves** - kept per game, next to its save states.
- **Save folder** - optionally mirror every game's saves to a folder you pick (SD
  card, a synced folder), so backups and moving to another device are file copies.
- **Fast-forward** - hold **R2**; 2x, 3x or 4x, picked in the menu.
- **Rewind** - hold **L2** to play the last ~15 seconds backwards (1x to 4x, picked in
  the menu); let go to carry on from there. Off in hardcore mode, and unassigning it in Settings > Controller turns off
  its history too.
- **Shaders** - Off, LCD Grid, Scanlines and Scale2x built in, plus the libretro slang shader library: browse its folders in the Shader page, download a shader, and use it (translated to OpenGL ES with glslang and SPIRV-Cross).
- **Tilt-shift** - a soft blur at the top and bottom of the picture (Off, Light, Strong).
- **Screen options** - integer scaling, aspect ratio (Original, 4:3, 16:9, Stretch) and
  pixel-perfect output.
- **Performance overlay** - FPS, or FPS and CPU, over the game (Settings).

Press **BACK** in a game for the menu: resume, save state, load state,
fast-forward speed, rewind speed, shader, tilt-shift, integer scaling and quit.

### Your saves

Each game has its own folder, named by platform and ROM checksum, so it follows the
game wherever the ROM file is:

```
<platform>/<Title> [<code>-<CRC32>]/
    game.sav          the game's own save
    states/slotN.ss   save states
    pack.json         the companion pack picked for it
```

They live in the app's private storage. **Settings > Save folder** keeps a copy of
all of them in a folder you choose with the system folder picker:

- Games still play from the private copy. It's copied to the folder after each in-game
  save and save state, on pause and on quit, and newer saves already in the folder
  (from another device) are taken in when a game starts.
- The first time, every save is copied over and checked before the folder is used.
- If a save changed in both places, the newer one is kept and the other is saved next
  to it as `game.sav.conflict-<time>`. Nothing is overwritten silently.
- If the folder can't be reached (SD card out), the game plays from the private copy
  and the folder catches up once it's back.
- Companion packs and the ROM list stay private.

On Android, overwriting a slot from **Save state** keeps its previous version
on the device. Open **Load state** and scroll past the numbered slots to find
**Previous save in slot**. The extra recovery copies stay in private storage.

Before a Companion Pack can write to game memory, Android saves a recovery
state. If that fails, the pack cannot write. **Load state** lists **Before pack
changes** and, on later sessions, **Before pack changes this session**. These
recovery files also stay on the device.

To back up, copy the folder. To move to another device, copy it there and pick it as
the save folder: each game finds its saves by checksum, whatever the file is called.

### Controls

These are the defaults. Change them in **Settings > Controller**.

| Thor      | Game                |
| --------- | ------------------- |
| D-pad     | D-pad               |
| A / B     | A / B               |
| L1 / R1   | L / R               |
| Start     | Start               |
| Select    | Select              |
| R2 (hold) | Fast-forward        |
| L2 (hold) | Rewind              |
| BACK      | Quick menu (always) |

- **Button mapping** lists every game button and the Thor button that presses it. Pick a
  row, press a button, done. A button used elsewhere swaps places with it. **Reset to
  default** restores the table above.
- **Hotkeys** has nine actions: open the quick menu, toggle companion focus, fast-forward (hold or toggle), rewind (hold),
  quick save state, quick load state, next and previous save slot, and exit game. Each
  is one button, or the **hotkey button** plus a button. The hotkey button is none by
  default. While you hold it nothing reaches the game; a button it shares with a game
  button reaches the game when you let go.
- BACK always opens the quick menu, so you can't lock yourself out.
- A and B now match the labels on the Thor's buttons. To swap them back, use
  Settings > Controller > Button mapping.

### Artwork

By default every game is drawn as a cartridge with a text label. **Settings > Scraping**
puts cover art on the label. Choose where covers come from under **Scraping › Providers**; a scrape tries them in this order:

- **An artwork folder** another launcher filled (ES-DE, RetroArch thumbnails, or a plain
  folder of images named like your ROMs). GBADuo only reads it. Images are matched by the
  ROM's file name, its title, game code or checksum; screenshots, logos and other
  platforms' folders are ignored.
- **SteamGridDB**, with your own free API key (steamgriddb.com > profile > Preferences >
  API). Game titles are sent to steamgriddb.com to find the cover.

**Scrape library** finds art for every game, folder first. Nothing goes online until you
press it. It skips games that already have a cover and games whose cover you removed.
In **Library > Game settings** you can search SteamGridDB for one game and choose its
cover, use the artwork folder, remove the cover, or reset the game so scraping can set
it again.

## Companion packs

Packs live in their own repo,
[gba-duo-companions](https://github.com/khumam/gba-duo-companions). Install one from
the app with **⋮ > Companion pack > Get from the web…**, or download a pack's `.zip`
from its [releases](https://github.com/khumam/gba-duo-companions/releases) and add it
with **⋮ > Import pack…**.

Every pack copies one screen of its game (the Bag window, the pause menu, the save list) and keeps it live from the game's memory. Tap a tile to open it, and in many packs change the game from the second screen. A few of the 12 shown here; every pack has an overview sheet in [`overview/`](https://github.com/khumam/gba-duo-companions/tree/main/overview).

<table>
<tr>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/pokemon-firered-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/pokemon-firered-companion-overview.png" alt="Pokémon FireRed companion pack"></a><br><sub><b>Pokémon FireRed</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/pokemon-emerald-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/pokemon-emerald-companion-overview.png" alt="Pokémon Emerald companion pack"></a><br><sub><b>Pokémon Emerald</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/golden-sun-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/golden-sun-companion-overview.png" alt="Golden Sun companion pack"></a><br><sub><b>Golden Sun</b></sub></td>
</tr>
<tr>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/zelda-the-minish-cap-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/zelda-the-minish-cap-companion-overview.png" alt="Zelda: The Minish Cap companion pack"></a><br><sub><b>Zelda: The Minish Cap</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/metroid-fusion-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/metroid-fusion-companion-overview.png" alt="Metroid Fusion companion pack"></a><br><sub><b>Metroid Fusion</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/castlevania-aria-of-sorrow-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/castlevania-aria-of-sorrow-companion-overview.png" alt="Castlevania: Aria of Sorrow companion pack"></a><br><sub><b>Castlevania: Aria of Sorrow</b></sub></td>
</tr>
<tr>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/fire-emblem-the-sacred-stones-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/fire-emblem-the-sacred-stones-companion-overview.png" alt="Fire Emblem: The Sacred Stones companion pack"></a><br><sub><b>Fire Emblem: The Sacred Stones</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/mario-luigi-superstar-saga-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/mario-luigi-superstar-saga-companion-overview.png" alt="Mario & Luigi: Superstar Saga companion pack"></a><br><sub><b>Mario & Luigi: Superstar Saga</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/harvest-moon-fomt-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/harvest-moon-fomt-companion-overview.png" alt="Harvest Moon: FoMT companion pack"></a><br><sub><b>Harvest Moon: FoMT</b></sub></td>
</tr>
<tr>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/mother-3-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/mother-3-companion-overview.png" alt="Mother 3 companion pack"></a><br><sub><b>Mother 3</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/zelda-a-link-to-the-past-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/zelda-a-link-to-the-past-companion-overview.png" alt="Zelda: A Link to the Past companion pack"></a><br><sub><b>Zelda: A Link to the Past</b></sub></td>
<td align="center" width="33%"><a href="https://github.com/khumam/gba-duo-companions/tree/main/final-fantasy-vi-advance-companion"><img src="https://raw.githubusercontent.com/khumam/gba-duo-companions/main/overview/final-fantasy-vi-advance-companion-overview.png" alt="Final Fantasy VI Advance companion pack"></a><br><sub><b>Final Fantasy VI Advance</b></sub></td>
</tr>
</table>

**28 packs** for these games:

- **Pokémon**: FireRed, LeafGreen, Emerald, Ruby, Sapphire, Light Platinum, Unbound, Monomyth
- **Zelda**: The Minish Cap, Oracle of Ages, A Link to the Past
- **Metroid**: Fusion, Zero Mission
- **Castlevania**: Aria of Sorrow, Circle of the Moon, Harmony of Dissonance
- **Fire Emblem** and **Fire Emblem: The Sacred Stones**
- **Golden Sun** and **The Lost Age**, **Mario & Luigi: Superstar Saga**, **Super Mario Land 2**
- **Final Fantasy VI Advance**, **Final Fantasy Tactics Advance**, **Advance Wars**
- **Harvest Moon: Friends of Mineral Town**, **Mother 3**, **Dragon Ball Z: Legacy of Goku II**

Per-pack pages, versions and game codes are in the
[pack list](https://github.com/khumam/gba-duo-companions#packs).

Pokémon FireRed and LeafGreen come in three looks each. The pack list has versions,
game codes and per-pack notes. Want a pack for another game?
[Open an issue](https://github.com/khumam/gba-duo/issues), or make one.

## Make your own pack

A pack is a folder with:

- `manifest.json` - its id, name and which games it's for (game code or CRC32);
- `layout.json` - the screen: boxes, text, images, bars, lists, tabs and pages;
- `style.css` - real CSS: flex and grid layout, colors, borders, shadows, fonts and transitions;
- `main.lua` - an `update()` that reads the game's memory and returns the values the layout shows.
  Its `actions` run on taps; with the `memory-write` permission and the player's
  consent they can also change the game (see [Changing the game](docs-packs/companion-pages.md#changing-the-game)).
  `gfx.layers` draws the game's live map from memory as an image.
- `game.lua` (optional) - a script that runs against the game every frame. It describes
  the game's world for **Wide view** and, with consent, can write memory
  ([game script](docs-packs/game-script.md)).

The guides are in [`docs-packs/`](docs-packs/):
[styling the companion](docs-packs/companion-styling.md),
[pages and buttons](docs-packs/companion-pages.md) and the
[game script and Wide view](docs-packs/game-script.md), with examples in
[`docs-packs/examples`](docs-packs/examples).

<details>
<summary><strong>Preview a pack in the browser</strong></summary>

The [companion simulator](https://github.com/khumam/gba-duo-companion-simulator)
renders a pack the way the app does. Open a pack folder, edit its layout, CSS and
sample data side by side, and see the result straight away. It doesn't run the
pack's Lua, so you feed it sample data in `preview-data.json`.

</details>

## Privacy

GBADuo has no accounts, ads or analytics. It only goes online when you ask it to: for
RetroAchievements while you're logged in, and for SteamGridDB when you search or scrape
artwork (game titles only). Your games, saves and packs never leave your device, unless
you pick a save folder that syncs somewhere.

<details>
<summary><strong>AI tooling note</strong></summary>

This project uses AI-assisted development tools, such as Claude Code, to help with code generation, refactoring, and documentation. All changes are still reviewed by the maintainer and tested before release.

</details>

## Building from source

You need JDK 17, the Android SDK and NDK `27.2.12479018`, and the mGBA submodule:

```sh
git clone --recurse-submodules https://github.com/khumam/gba-duo.git
cd gba-duo
./gradlew assembleRelease
```

The APK lands in `app/build/outputs/apk/release/`.

## Credits

<details>
<summary>mGBA, Lua, glslang, SPIRV-Cross, AndroidX</summary>

- [mGBA](https://mgba.io) by Vicki Pfau (endrift) and contributors runs the games (MPL 2.0;
  source in [`engine/mgba`](https://github.com/mgba-emu/mgba)).
- [Lua](https://www.lua.org) by PUC-Rio (MIT) runs the companion packs' scripts.
- [glslang](https://github.com/KhronosGroup/glslang) (BSD-3 / Apache 2.0 / MIT, in [`engine/glslang`](engine/glslang)) and
  [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) (Apache 2.0, in [`engine/spirv-cross`](engine/spirv-cross))
  translate libretro's slang shaders for OpenGL ES. The shaders themselves are downloaded on request from
  [khumam/gba-duo-slang-shaders](https://github.com/khumam/gba-duo-slang-shaders), a copy of
  [libretro/slang-shaders](https://github.com/libretro/slang-shaders) with a few presets added (sonkun's, and Guest's
  crt-guest-advanced), each under its own license (see its files).
- AndroidX, Jetpack Compose, Material Components and Kotlin (Apache 2.0).
- The Harvest Moon pack's memory map comes from
  [Data Crystal](https://datacrystal.tcrf.net/wiki/Harvest_Moon:_Friends_of_Mineral_Town/RAM_map)
  and samurai goroh's code guide; the FireRed pack's from the
  [pret](https://github.com/pret) decompilation and the Ironmon-Tracker.

</details>

## License

GBADuo is free software under the [GNU GPL v3](LICENSE): you can share and change
it, and anything built from it must stay open source under the same license.

GBADuo is a fan project, not affiliated with or endorsed by Nintendo, Game Freak,
Creatures, The Pokémon Company, Marvelous or Camelot. Pokémon, Harvest Moon, Metroid,
The Legend of Zelda, Golden Sun and all related names are trademarks of their respective owners; Game Boy, Game Boy Color and Game
Boy Advance are trademarks of Nintendo. AYN Thor belongs to its maker. No games, BIOS
or game art are included: use your own legally dumped ROMs.
