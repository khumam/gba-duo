# GBADuo for Linux (experimental)

See the [handheld build and SD installation guide](handheld/README.md) for TrimUI Brick and PortMaster.

A standalone SDL3 player for GBA, GB and GBC ROMs, including ZIP and 7z archives. It uses the
same mGBA core, rcheevos library, typefaces and GLES shader sources as Android.
The SDL frontend supports gamepads, keyboards and touch controls.

## Build and run

Install CMake 3.22+, a C++17/C11 toolchain, SDL3 (3.2+) and the development libraries below.
On Debian 13, install `build-essential cmake libsdl3-dev libfreetype-dev libpng-dev zlib1g-dev libjpeg-dev libcurl4-openssl-dev libjson-c-dev libarchive-dev libssl-dev ca-certificates libegl-dev libgles-dev python3 python3-pil`.
Python is optional and used only by the tests.

From the repository root, run

```sh
git submodule update --init engine/mgba
cmake -S linux -B linux/build -DCMAKE_BUILD_TYPE=Release
cmake --build linux/build --parallel 4
ctest --test-dir linux/build --output-on-failure
linux/build/gbaduo --fullscreen "/path/to/roms"
```

The default Linux build enables shader translation when EGL and GLES are
available. Use `-DGBADUO_SLANG=OFF` for the smaller software-only build.
The vendored shader toolchain increases build time and memory use.

Omit `--fullscreen` for a resizable window. The player preserves the native
aspect ratio. If audio initialization fails, play continues silently.

## External launchers

Frontends can supply a path or a local file URI as a positional argument or via
`--rom`, `--file` or `--path`. Uppercase keys and `--key=value` work too.
A raw path keeps literal percent, plus, hash and question mark characters.
A file URI is decoded once. Remote hosts and Android content providers are
unavailable on Linux. Use the local mount path for a document portal or SD card.

```sh
gbaduo --fullscreen --rom "/media/games/Example Game.gba"
gbaduo --file=file:///media/games/Example%20Game.gba
```

On Linux a second launch sends the ROM to the current player for that user
and save directory. The first player finalizes the old session, including any
enabled auto save, before opening the next cartridge. The installed desktop
entry accepts one URI via Open With. Direct launches also update Recent,
last played and playtime, and use the same companion card as library play.
The launcher keeps the existing folder, filter, selection and favorites.

## Handheld and AppImage builds

On a Debian 13 ARM64 handheld, unpack `GBADuo-handheld-aarch64.tar.gz`
and run `GBADuo/GBADuo.sh` to start fullscreen. Add a ROM or directory as
an optional argument. Use `GBADuo/AppRun` for windowed play. Keep the
directory together. The package includes SDL3 and its runtime dependencies
and uses the device's libc, display server and graphics drivers.

The single-file alternative is `GBADuo-aarch64.AppImage`. Mark it executable
and launch it. On devices without FUSE, set `APPIMAGE_EXTRACT_AND_RUN=1`.
Settings → About offers a manual update check. When running an AppImage,
Automatic updates can also be enabled explicitly for library startup.
The release must be newer and have a matching architecture, standard
`GBADuo-aarch64.AppImage` or `GBADuo-x86_64.AppImage` filename and SHA-256
digest in GitHub's latest stable release metadata. The updater checks the
download before replacing the file, saves the old image as `.previous` and
takes effect at next launch. To roll back, quit the app and launch the
previous image. Automatic installation requires a writable, user-owned
AppImage. Extracted handheld installations are updated by replacing the
application directory. Saves are kept separately by default.

For packaging on the target Linux architecture, install the build into a
staging prefix, then run the packaging script with Python 3 and squashfs-tools.
The last two arguments are optional for a handheld-only build. Use a matching
[AppImage type 2 runtime](https://github.com/AppImage/type2-runtime/releases)
and its published SHA-256.

```sh
cmake --install linux/build --prefix linux/build/dist
python3 linux/package_linux.py linux/build/dist \
    --runtime "$RUNTIME" --runtime-sha256 "$RUNTIME_SHA256"
```

## Library

Run `gbaduo` without arguments to reopen the last library. On first launch,
press A to browse folders. Use Up/Down to highlight a directory, A to enter,
Left for its parent, X to use the displayed folder and B to cancel. The
library scans configured folders and their subfolders, skipping hidden entries. Passing
a different directory on the command line replaces those roots. Passing a ROM file
directly bypasses the library.

The archive reader selects the first supported regular cartridge entry,
skipping macOS metadata. Encrypted ROMs, entries above 32 MiB and archives
without a supported ROM are rejected. The library uses the inner filename
and cartridge header. The decompressed CRC identifies saves, settings,
achievements and pack assignments. A temporary private copy exists only
during play. Patches produce a new, uncompressed file beside the archive.

Selection, view, filter, favorites and the 20 most recent games are stored
in `library-v1` alongside saves. Favorites and Recent use the file name,
including its extension, as on Android. Moving a ROM preserves both marks.
Two ROMs with the same file name share marks. Saves remain keyed by CRC.
The carousel supports continuous drag, fling and snap with mouse or touch.
Filters skip empty categories.

| Action | Keyboard | SDL gamepad |
| --- | --- | --- |
| Browse | Arrows | D-pad |
| Jump five games | Page Up / Down | L1 / R1 |
| Cycle All, Recent, Favorites, Packs, GBA, GBC, GB | Q / E | L2 / R2 |
| Switch shelf / list | Tab | Select (Back) |
| Toggle favorite | F | R3 |
| Settings | O | Start |
| Companion pack | Y | Y (North) |
| Game settings | X | X (West) |
| Use displayed folder | X | X (West) |
| Play / enter folder | Enter | A (South) |
| Cancel / quit library | Escape | B (East) |

Keep the generated `fonts/` directory beside the executable when copying a
build. `cmake --install linux/build --prefix /path/to/install` installs both
under `bin/`. Keep the SDL3, FreeType, PNG, JPEG, zlib, curl, libarchive, libcrypto and json-c runtime libraries
installed, plus EGL and GLES for the shader-enabled build.

## Companion packs

Press Y on a game. Choose a matching pack, None to detach it, Import pack
for a ZIP or directory containing `manifest.json`, or Get from the web
for the GBADuo catalog. Confirm installation before replacing an existing
pack. Downloads are checked against the catalog SHA-256 when provided.
Local packs live in `packs/<id>/` beside saves. The local `<crc>.pack`
file stores the assignment. The Packs filter includes installed packs and
cached catalog matches. A pink sticker marks an installed match by game
code. The player checks any CRC and revision constraints at launch.

With Active selected and a second display available, Y opens the carousel
on that display. From the single-screen picker, press Right for the same
carousel. In Get from the web, Up and Down select a pack and Right opens
the details. The preview uses a bundled overview first, then a cached
catalog image. PNG and JPEG work out of the box. WebP requires
`libwebp.so.7` on the device. Move left or right between cards and up or down to read.
A applies or confirms, B returns, X reloads and Y detaches the pack.
Select (Tab) switches between the carousel and the full catalog.
Swipe horizontally across the preview cards to navigate or drag vertically
in the details to read. During a download, B closes the pack screen and
keeps the transfer running. X cancels the foreground transfer. One pack
can download at a time. Installation finishes in the library for the
original ROM, even after the selection changes. It waits for gameplay to
finish and does not replace a newer assignment. Exiting the app cancels
unfinished transfers.
Start (O) shows installed packs. R3 (F) there asks before removing a
pack from every game. Removal archives its files under
`packs/.removed-<id>-<timestamp>` and clears the affected assignments.

The library checks for updates on startup with a 12-hour cache. The
browser reuses the index for six hours and keeps it available offline.
HTTPS downloads are limited to 8 MiB. The installer checks the release ID
and version before replacing files. Confirming another GBA region only
allows a different fourth code character for that ROM and pack fingerprint.
The manifest CRC, revision, script probe and memory-write checks still apply.

During play, Tab or an unassigned Y toggles the companion. You can also
bind the companion hotkey. On one screen the overlay pauses gameplay.
Use arrows or the D-pad, Enter or A to activate and Escape or B to go back.
On a second display use touch or mouse while play continues. Drag to scroll.

Linux links the Android Lua sandbox and vendored Lua sources. It runs
`update(ui)`, actions and `game.lua` callbacks on the emulator thread.
Memory writes require a manifest declaration, Packs can change games in
Settings, approval for this game and pack fingerprint, and a successful
`<crc>.before-pack` state backup. To restore it, open the game menu with F1 or the
configured menu hotkey and choose Load state → Before pack changes. The pack
stays active, including authorized frame hooks, and the original backup is
retained. To keep the restored game free of further changes, disable writes
before launching. Writable frame hooks request consent on their first frame
when the global setting permits it. Hardcore blocks write-capable packs.
Only install packs from trusted authors. Save mirroring shares the selected pack ID in
`pack.json` and propagates clearing the selection. Pack files, regional
approvals and write permissions stay on each device.

### Widgets and styling

The SDL frontend reads the Android layout JSON, the built-in Android CSS
and each stylesheet in manifest order. It implements all twelve widget
types: column, row, box, tabs, pages, button, input, text, list, bar, image
and spacer. Tabs keep independent selection. Pages use their named UI key
and history. List actions bind to their item and index.

- Select a field with A, Enter or touch. Type with a keyboard, or use the
  D-pad to show the controller keyboard. A types, Y shifts, X deletes,
  L inserts a space, Start submits and B closes. Changes update the UI key
  immediately. Submit actions receive the typed value as `{text}`.
- Long-press a draggable item for half a second, then move it onto a drop
  target. Drop actions can read the payload with `{drag}` or a path such
  as `{drag.id}`. Moving before the long press scrolls the panel.
- Pinch or use the mouse wheel over zoomable content. Pan by dragging
  while enlarged. The pack's zoom buttons share the scale with Lua.
- The renderer supports responsive styles, flex, grid, stack, absolute
  and relative positioning, scrolling, clipping, gradients, backgrounds,
  CSS transforms and transitions. Font and image URLs resolve inside the
  pack. Roboto is bundled under Apache 2.0 (see `fonts/Roboto-LICENSE.txt`).

Visual parity is still approximate. FreeType text, edge antialiasing,
shadows and complex combinations of wrapping, grid sizing and transforms
can differ from Compose. Linux uses a separate controller keyboard. The
catalog and secondary display use SDL input and window management.

## Settings

Open Settings with Start or O. Up/Down moves between cards, A/Enter
confirms and B/Escape cancels. L/R jumps five entries. Select ROM folders
to add another folder or remove one after confirmation. Removing a folder
does not delete its contents.

- The library caches ROM headers, CRC32 values and archives with no ROM in
  `rom-index-v1`. Changing file size or modification time invalidates an entry.
  A scan drops entries for files no longer in the library.
- Scraping → Providers accepts a local PNG or JPEG folder and a SteamGridDB
  API key. Local matches use filename, title, game code or CRC32. Keep
  local images at their original paths. SteamGridDB receives game titles
  when you use online search or scraping. B cancels a network job.
- Save folder reconciles saves in both directions on launch and copies out
  while playing and on exit. A worker merges pending requests after state
  saves, focus loss or a change to the battery save (checked every 180 frames).
  Exit waits up to three seconds for the last copy. If the save folder is
  unavailable, the session warns once and keeps using its local copy.
  Android-style platform folders with matching
  CRC suffixes are recognized, including renamed titles. Battery RAM is
  stored as `game.sav`, quick slots as `states/slot1.ss` through `slot9.ss`.
  Auto states stay local in `<crc>.auto`. Older auto states in the mirror are
  left untouched. A loose `<ROM stem>.sav` can seed a missing save. For a
  conflict at startup the newer file wins. During gameplay and on exit the
  live session wins if both files changed. A verified conflict copy remains
  beside the remote file. A remote-only change waits for the next startup.
  Removing the mirror leaves files intact.
  Back up existing folders before sharing saves between emulator versions.
- Auto save on exit and Auto load on launch are initially off. Losing focus
  pauses gameplay and triggers auto save when enabled. Save imports work
  offline and sync when the configured folder becomes available again.
- F1 opens the Quick Menu. Use the D-pad and A/B, keyboard or touch to
  select a state slot, check achievements, adjust the picture, set
  fast-forward (2–4×) or rewind (1–4×). Fast-forward uses audio stretching.
  Canceling the slot picker resumes play. Picking a slot manually leaves
  the hotkey slot unchanged. Per-game Shader → Default and legacy Off
  follow the global choice on launch.
- Audio targets 50 ms or the device minimum, whichever is larger. Empty
  queues raise the target by 10 ms at most once every two seconds, up to
  twice the initial target. Normal playback steers the core by at most 0.5%.
- Tap a game to select it, then tap it again to play. Swipe to navigate
  the shelf, game list or settings.
- Controller → Button mapping swaps occupied buttons. Hotkeys supports
  single buttons, triggers and combinations. Set Hotkey button, then hold
  it when assigning another shortcut. Y clears an assignment. R2 defaults
  to fast-forward, L2 to rewind. Fast-forward supports hold and toggle.
  The nine quick slots remember the current slot per game.
- Touch controller enables a multi-touch overlay. In Touch layout, drag a
  button or use L/R to select it and the D-pad to move it. X resets the
  draft, A saves and B discards. In text fields use a keyboard, or press
  the D-pad to open the gamepad keyboard. A types, Y shifts, X deletes,
  L inserts a space and Start submits.
- Picture includes the four built-in presets, color correction, tilt-shift,
  aspect ratio, integer scaling and FPS/CPU overlay. The shader library
  fetches a pinned GitHub tree and selected preset dependencies. EGL uses
  an offscreen render target. Software filters approximate the built-ins
  when GLES is unavailable. GLES uses Android's area downsampling shader
  after integer prescaling for fractional viewports, except for the LCD grid
  and library shader chains. Tilt-shift runs in two passes at output size.
  Packs can supply an Ambient grade and lighting. The GBA layer probe
  supplies depth and floor scroll for the Android lighting shader. The
  software fallback uses a color grade and CPU blur without depth lighting.
- Companion screen uses another display when available. Active shows
  a clock, date, game count, playtime, last game and battery status in
  the library. The clock follows the system's local time, refreshes each
  minute and yields to the browser when Y is pressed. During play it shows the
  assigned pack or cartridge information. Blank with art uses a faded
  cartridge. Off leaves the other display free.
- RetroAchievements follows the Android approval gate. Public builds default
  to softcore submissions. Configure with `-DRA_HARDCORE_APPROVED=ON` only
  for a review or approved build. This enables Hardcore submissions when
  the player also turns on Hardcore, with a separate achievement cache.
  Hardcore mode clears cheat
  activation and blocks states, fast-forward and rewind. The active client
  controls when the game may pause for a menu. Losing focus still pauses
  immediately. Loading a state or releasing rewind resets runtime progress.
  Achievements
  become available per game after a successful online load. The account
  token and SteamGridDB key are stored unencrypted in the owner-only
  preferences file. The password is used for login only.
- Language offers system default, English and Spanish. Companion layouts
  translate fixed labels, tab titles and input hints from the Android JSON
  dictionaries. A pack-specific entry overrides the shared translation.
  Lua values and action parameters keep their original text. Some Linux prompts
  are English only. About checks the latest release tag and opens the
  source and support links. Linux does not install Android APK updates.

Open Game settings with X. Shader and color selections follow the global
setting until overridden per CRC32. Cover can preview SteamGridDB results,
match local artwork, choose an image, suppress scraping or reset the lock.
Cheats browses a cached online database and accepts RetroArch and mGBA
`.cht` imports. Search and toggle supported RetroArch entries, then choose
Save changes. Apply a patch writes a new IPS, UPS or BPS patched ROM.
Load .sav file accepts nonempty saves up to 1 MiB. Confirmation backs up
the previous save and archives the auto state.

### Achievement details

Game settings → Achievements shows the last list for the active account and
mode. Unlocked goals appear first. The Quick Menu shows the current list,
points and measured progress. A keeps the list open and B returns to the menu.
During gameplay, game summaries, unlocks, warnings and connection changes appear
one at a time at the top right. Badge images are requested asynchronously.
Older text caches remain readable until the next game refresh.

## In game

| Action | Keyboard | SDL gamepad |
| --- | --- | --- |
| Move | Arrow keys | D-pad |
| A / B | X / Z | South / East |
| L / R | A / S | Left / right shoulder |
| Start / Select | Enter / Backspace | Start / Back |
| Confirm exit | Escape | Guide or hold Start + Select for one second |

The exit dialog defaults to Keep playing. Press Right and A to quit.
A modifier mapped to a game button produces a three-frame tap when released
alone. Holding it for a combination consumes the second button until released.
The player rechecks display placement when monitors connect or disconnect.

## Legacy Android data

To migrate a backup, place the contents of the old Android `files` directory
under the Linux save directory. Opening a game's settings or launching it
checks `saves/<ROM stem>.sav`, `states/<lowercase CRC32>/` and
`pack_assignments.json`. The player imports slots 1–9, `auto.ss` and
`before-pack-write.ss`. The selected pack must be installed separately.
No write or region approval transfers with a selection.

Linux retains the original files, preserves existing destinations and records
consumed entries in `<crc>.migrated` to avoid reapplying old assignments.
The ROM filename must match the backup for name-based saves and pack entries.

## Saves and testing

In-game battery saves use the ROM CRC32 as the filename. On Linux the default
directory is `$XDG_DATA_HOME/gbaduo` (normally `~/.local/share/gbaduo`).
Use `--save-dir DIR` to choose an existing writable directory. The player
prints the save path at launch. Preferences are stored in `preferences-v1`
under the same directory.

The smoke test uses SDL dummy drivers and synthetic cartridges. It checks
invalid input, GBA startup and GB/GBC battery RAM across two launches.
Use `--frames N` to exit after a fixed number of frames for automated runs.

The library test sends SDL controller events to the frontend, launches a
synthetic GBA cartridge, returns to the shelf and checks persisted state.
It also writes `shelf.bmp` and `list.bmp` into the build directory.

The List and Shelf fixtures in `tests/android/` are reference renders of the
Android LibraryActivity with the same eight sample filenames, Daybreak
selected, English, API 34, mdpi, using Robolectric native graphics. With
Pillow installed at configure time, CTest checks the Linux screenshots
against these references. Run `python3 linux/tests/compare.py linux/build`
to compare existing captures. The 640×480 compact screenshots are for
manual inspection.

Settings, Game settings and 15 submenu references use the Android
activities at 960×540 with their initial focus. The image check compares
mean absolute RGB error against a threshold of 4/255. It does not cover
every dialog, scroll position, language or screen size. Behavior tests
exercise navigation, mappings, controller text input, touch coordinates,
overrides, offline catalogs, cheat conversion, Hardcore restrictions, sync
conflicts, imports and patches. The GLES test renders built-ins and a
local slang preset with a two-color pattern. It skips without a usable
EGL context. Tests use synthetic ROMs and require no online accounts.

The companion test runs a synthetic cartridge and a local ZIP with both
Lua scripts. It also uses `tests/widgets/` to exercise responsive sizing,
nested scrolling, pointer routing, typed drops, text entry and zoom.
With Pillow, `python3 linux/tests/compare_packs.py linux/build` compares
Classic, three Party CSS pages and the widget fixture to Android images
at 540×619, plus the catalog and carousel at 960×540. The Linux regression limit is 4/255 mean absolute RGB error.
Pass `--strict` to enforce the Android PackScreenshotTest threshold of at
most 0.2% of pixels having any channel off by more than 40.

The four example references live in `app/src/test/screenshots/`.
To regenerate the fifth reference using Android Compose, run
`./gradlew -I linux/tests/widgets.gradle :app:testDebugUnitTest --tests '*WidgetReferenceTest'`
from the repository root. Compare `linux/build/ref-widgets.png` to
`linux/tests/android/widgets.png` before replacing the latter.

Generate the browser references with the same command using
`--tests '*CatalogReferenceTest'`. The catalog fixture uses the Android
PixelPage widgets and the carousel uses CompanionShelfActivity. Compare
`ref-catalog.png` and `ref-browser.png` in the build directory with the
corresponding `pack-*.png` references in `linux/tests/android/`.

For an optional integration test with a local gbaduo-companions checkout,
run from the repository root after building with tests enabled.

```sh
cd linux/build
python3 ../tests/launcher_live.py ./gbaduo ../../../gbaduo-companions
SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy ./pack_live ../../../gbaduo-companions
```

This checks a second library scan, then loads Apotris 3.4.5, Final Fantasy VI
Advance (USA) and FireRed 1.0 with the catalog and packs from that checkout.
It runs each pack for 180 frames, checks Spanish layout text and saves BMP
captures in the working directory. It also runs each game in the player for
185 frames and verifies a Quick Menu save against its mirrored copy. All game
data stays in a temporary directory. Add `--online` to fetch the official catalog, previews and ZIPs
and exercise background downloads while selecting a different game.
It also tests updates by lowering the installed version in the temporary copy.
The ROMs and packs are never included in the application bundle.
