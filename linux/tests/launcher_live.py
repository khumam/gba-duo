"""Verify frontend launch and Android data migration with private, temporary saves."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zlib

binary = Path(sys.argv[1]).resolve()
repo = Path(sys.argv[2]).resolve()
env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy")


def launch(root, *args):
    p = subprocess.run([str(binary), "--save-dir", str(root), "--frames", "12", *args],
                       env=env, timeout=40, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if p.returncode or b"Could not restore" in p.stderr or b"Cannot open save" in p.stderr:
        raise RuntimeError(p.stderr.decode(errors="replace"))


for filename, pack in [
    ("Apotris (World) (v3.4.5) (Aftermarket) (Unl).gba", "apotris-companion"),
    ("Final Fantasy VI Advance (USA).gba", "final-fantasy-vi-advance-companion"),
    ("Pkmn FireRed v1.0 (Cleaned).gba", "pokemon-firered-companion"),
]:
    rom = repo / "ROMs" / filename
    crc = f"{zlib.crc32(rom.read_bytes()):08x}"
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        seed = root / "seed"
        seed.mkdir()
        (seed / "preferences-v1").write_text("autoSave 1\n")
        (seed / "library-v1").write_text('1 2 "/previous" "/previous/old.gba"\nF "/previous/old.gba"\n')
        launch(seed, "--rom", rom.as_uri())
        marks = (seed / "library-v1").read_text()
        assert marks.startswith('1 2 "/previous" "/previous/old.gba"') and 'F "old.gba"' in marks
        assert f'R "{rom.name}"' in marks
        prefs = (seed / "preferences-v1").read_text()
        assert 'lastPlayedTitle' in prefs and 'playtimeMs' in prefs
        state = (seed / (crc + ".auto")).read_bytes()
        assert state
        legacy = root / "states" / crc
        legacy.mkdir(parents=True)
        for name in ["slot1", "slot2", "slot9", "auto", "before-pack-write"]:
            (legacy / (name + ".ss")).write_bytes(state)
        (root / (crc + ".slot2")).write_bytes(b"existing")
        (root / "saves").mkdir()
        battery = seed / (crc + ".sav")
        if battery.exists() and battery.stat().st_size:
            shutil.copyfile(battery, root / "saves" / (rom.stem + ".sav"))
        shutil.copytree(repo / pack, root / "packs" / pack)
        (root / "pack_assignments.json").write_text(json.dumps({filename: pack}))
        (root / "preferences-v1").write_text("autoLoad 1\n")
        launch(root, "--PATH=" + rom.as_uri())
        for ext in [".quick", ".slot9", ".auto", ".before-pack"]:
            assert (root / (crc + ext)).read_bytes() == state
        assert (root / (crc + ".slot2")).read_bytes() == b"existing"
        assigned = root / (crc + ".pack")
        assert json.loads(assigned.read_text()) == {"packId": pack}
        if battery.exists() and battery.stat().st_size:
            assert "sav" in (root / (crc + ".migrated")).read_text().split()
        assigned.unlink()
        launch(root, "--file", str(rom))
        assert not assigned.exists()
        assert (legacy / "slot1.ss").read_bytes() == state
        print(f"{filename} {crc}: URI, raw path, legacy states, pack, no overwrite, detach OK")

if sys.platform.startswith("linux"):
    import time
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        first = repo / "ROMs" / "Pkmn FireRed v1.0 (Cleaned).gba"
        second = repo / "ROMs" / "Final Fantasy VI Advance (USA).gba"
        (root / "preferences-v1").write_text("autoSave 1\n")
        with subprocess.Popen([str(binary), "--save-dir", str(root), "--frames", "150", str(first)],
                              env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE) as running:
            deadline = time.monotonic() + 15
            while not (root / "7845fbdd.game").exists() and time.monotonic() < deadline:
                time.sleep(.02)
            assert running.poll() is None
            time.sleep(.35)
            launch(root, "--file", second.as_uri())
            assert running.poll() is None
            _, stderr = running.communicate(timeout=40)
            assert running.returncode == 0 and b"d708f5ab.sav" in stderr, stderr
        assert (root / "7845fbdd.auto").stat().st_size and (root / "d708f5ab.auto").stat().st_size
        print("Same player received second ROM, both auto states saved")
