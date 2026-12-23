# GBADuo on Linux handhelds

The reference target is a TrimUI Brick with one 1024×768 display. The frontend
runs its own mGBA core. The launcher and raw button defaults follow the
[PokeDaisy handheld port](https://github.com/keeganwhitacre/pokedaisy-brick/tree/f3a01b7e1a9ce9ee2425bcc5674be9f89f208776/linux).
The packages contain no games, saves, Companion Packs or firmware binaries.

## Install one build

| ZIP | Extract into | Launch |
| --- | --- | --- |
| NextUI-NXRedux | SD root | Tools → GBADuo, or open a game in `Roms/GBADuo (GBAD)`. Keep both Tools and Emus folders. |
| CrossMix | SD root | Apps → GBADuo |
| PortMaster | firmware ports directory | GBADuo.sh from Ports |

Use an AArch64 firmware with glibc, executable SD storage, SDL2 with a working
fullscreen driver, ALSA and joystick access. The launcher uses the current
panel size. SDL3 draws to a reusable software surface which the system SDL2
driver presents. Desktop X11 and Wayland are unnecessary. The package omits
GLES slang presets. Firmware-specific scaling and RGB orientation need an
on-device check.

On TrimUI the first Shelf scan includes GB, GBC, GBA and GBAD-tagged folders
under Roms and the app's roms directory. PortMaster also checks sibling gb,
gbc and gba folders. Use the folder picker to add folders later. Saves, pack
installs, settings and launch.log live in `Saves/GBADuo` on TrimUI or
`ports/gbaduo/data` on PortMaster. Back up this directory before switching
firmware. FAT volumes apply common file permissions to stored credentials.

## Controls and power

SDL mappings and an optional gamecontrollerdb.txt in the data directory take
priority over the unmapped TrimUI joystick fallback. The fallback maps right
A to confirm, bottom B to back, left Y to packs, and top X to secondary actions.
Menu marks favorites on Shelf and opens Quick Menu in game. Choose Companion
screen for the single-panel overlay. D-pad moves focus, confirm activates,
back navigates out and Menu returns to play. Quit returns to Shelf or, for
direct ROM launch, to firmware. Rewind retains up to 300 frames. Paused views
update at most about 31 times per second.

The launcher forwards USR1 (suspend), USR2 (resume) and TERM (exit). A firmware
power hook may send these to the launcher PID. Allow the process to handle
USR1 before freezing it. Enable Auto save in Settings for a state on suspend
or exit. The frontend also handles app background events. There is no Minarch
quick-resume or firmware power-button interception. CPU settings stay unchanged
by default. Set `GBADUO_CPU=performance` for the optional CrossMix ondemand
profile. The launcher restores prior governor and limits on ordinary or trapped
exit. Forced power loss and SIGKILL cannot run cleanup.

## Rebuild

Use a disposable Debian Linux build environment with CMake 3.22+, Python 3,
pkg-config, make, ca-certificates, curl, binutils and AArch64 GCC/G++ (on
Debian x86-64 install gcc-aarch64-linux-gnu and g++-aarch64-linux-gnu).
Use a native Linux build directory or Docker volume that supports symlinks.
Run the sysroot setup as root inside that environment. From the repository root
with engine/mgba initialized, run

```sh
mkdir -p /work
curl -fL https://www.libsdl.org/release/SDL3-3.2.10.tar.gz -o /work/sdl.tar.gz
linux/handheld/sysroot.sh /work/sysroot
linux/handheld/build.sh /work
python3 linux/handheld/package.py /work
```

The Debian bullseye compatibility sysroot is for testing on older firmware.
Review bundled library updates before public distribution. The packager checks
the binary and its recursive dependencies for AArch64 and GLIBC ≤ 2.33.
ZIPs appear in /work/dist. Firmware must provide the actual GLIBC version
reported at packaging time. For a NextUI SDK build use a separate empty build
directory, export NEXTUI_TOOLCHAIN pointing to x86_64-aarch64-nextui-linux-gnu
and BRICK_SYSROOT pointing to a writable copy of its aarch64-nextui-linux-gnu/libc
with the corresponding development dependencies installed. Skip sysroot.sh.
Use the same --sysroot path when packaging.

## Verification

Run the regular Linux CTest suite for launcher paths, signal events, virtual
joystick input and 640×480, 1024×768 and 1280×720 surfaces. On ARM64 with
system SDL2, run the following from a temporary directory using absolute paths.

```sh
python3 "$REPO/linux/tests/handheld_live.py" /work/dist "$ROM"
GBADUO_HANDHELD=trimui GBADUO_VIDEO=firmware SDL_VIDEODRIVER=dummy SDL_AUDIO_DRIVER=dummy \
    "$REPO/linux/build/pack_live" "$COMPANIONS"
```

For a real Brick verify cold boot from Tools and a ROM shortcut, all physical
buttons, audio after sleep, state reload, pack browsing over HTTPS, SD writes,
sustained frame rate and return to the launcher. Repeat per firmware.
