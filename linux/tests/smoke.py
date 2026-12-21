"""Boot synthetic cartridges without a display, controller or real ROM files."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy")


def run(path, expected=0):
    result = subprocess.run(
        [sys.argv[1], "--save-dir", str(path.parent), "--frames", "8", str(path)],
        env=env, timeout=10, capture_output=True, text=True,
    )
    if result.returncode != expected or "Audio disabled" in result.stderr:
        raise RuntimeError(f"{path.name}: exit {result.returncode}\n{result.stderr}")


with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    invalid = folder / "invalid.gba"
    invalid.write_bytes(b"invalid")
    run(invalid, 1)

    gba = bytearray(32768)
    gba[:4] = bytes.fromhex("fe ff ff ea")  # ARM branch to self
    gba[0xb2] = 0x96
    path = folder / "loop.gba"
    path.write_bytes(gba)
    run(path)

    special = folder / "plus+space #100%?.gba"
    special.write_bytes(gba)
    for args, expected in [
        ([special.as_uri()], 0),
        (["--ROM", str(special)], 0),
        (["--path=" + special.as_uri().replace("file:///", "file://localhost/")], 0),
        (["--file", special.as_uri() + "?test=1#part"], 0),
        (["file://remote/rom.gba"], 2),
        (["file:///bad%00.gba"], 2),
        (["file:///bad%z.gba"], 2),
        (["https://example.com/game.gba"], 2),
    ]:
        proc = subprocess.run([sys.argv[1], "--save-dir", str(folder), "--frames", "2", *args],
                              env=env, timeout=10, capture_output=True)
        if proc.returncode != expected:
            raise RuntimeError(f"launcher {args}: {proc.stderr}")

    archive = folder / "archived.ZIP"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("__MACOSX/._loop.gba", b"metadata")
        z.writestr("docs/info.txt", b"notes")
        z.writestr("nested/loop.GBA", gba)
        z.writestr("second.gba", b"invalid")
    run(archive)
    with zipfile.ZipFile(archive, "w") as z:
        z.writestr("manifest.json", b"{}")
    run(archive, 1)

    for system in ("gb", "gbc"):
        dest = folder / system
        dest.mkdir()
        rom = bytearray(32768)
        rom[0x100:0x108] = bytes.fromhex("c3 50 01 00 ce ed 66 66")
        rom[0x143] = 0x80 if system == "gbc" else 0
        rom[0x147:0x14a] = bytes([3, 0, 2])  # MBC1, battery, 8 KiB RAM
        # Enable cartridge RAM, increment its first byte once, then loop.
        code = bytes.fromhex("3e 0a ea 00 00 21 00 a0 34 18 fe")
        rom[0x150:0x150 + len(code)] = code
        path = dest / ("counter." + system)
        path.write_bytes(rom)
        (dest / "saves").mkdir()
        (dest / "saves/counter.sav").write_bytes(bytes([41]) + bytes(8191))
        run(path)
        save, = dest.glob("*.sav")
        assert save.read_bytes()[0] == 42
        assert (dest / "saves/counter.sav").read_bytes()[0] == 41
        before = save.read_bytes()[0]
        run(path)
        if save.read_bytes()[0] != (before + 1) % 256:
            raise RuntimeError(f"{system}: battery save did not survive restart")

        # A resumed counter stays in its loop. A cold boot increments RAM again.
        mirror = dest / "mirror"
        mirror.mkdir()
        prefs = dest / "preferences-v1"
        prefs.write_text(f'autoSave 1\nmirror "{mirror}"\nshader 1\ncolor 1\ntilt 1\naspect 1\n')
        run(path)
        state, = dest.glob("*.auto")
        if not state.stat().st_size or (mirror / state.name).exists():
            raise RuntimeError("Auto state must exist on this device only")
        before = save.read_bytes()[0]
        prefs.write_text('autoLoad 1\nshader 2\ncolor 2\ntilt 2\ninteger 1\naspect 2\nperf 2\n')
        run(path)
        if save.read_bytes()[0] != before:
            raise RuntimeError("Auto load did not resume execution")
        prefs.write_text('shader 3\ntouch 1\naspect 3\n')
        run(path)
        if save.read_bytes()[0] != (before + 1) % 256:
            raise RuntimeError("Disabling auto load did not cold boot")


        zipped = dest / "game.zip"
        with zipfile.ZipFile(zipped, "w", zipfile.ZIP_DEFLATED) as z:
            z.write(path, path.name)
        run(zipped)
        if len(list(dest.glob("*.sav"))) != 1 or save.read_bytes()[0] != (before + 2) % 256:
            raise RuntimeError("Archived cartridge did not share the original save")
