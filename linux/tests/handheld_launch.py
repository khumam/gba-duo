"""Exercise the actual zip layout and launcher arguments on a fake SD card."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from handheld.package import package

with tempfile.TemporaryDirectory(prefix='GBADuo SD ') as temp:
    sd = Path(temp)
    stub = sd/'stub'
    stub.write_text("""#!/bin/sh
printf '%s\\n' "$GBADUO_HANDHELD" "$GBADUO_VIDEO" "$GBADUO_ROM_DIRS" "$@" >"$REPORT"
exit 7
""")
    stub.chmod(0o755)
    package(sd, {'gbaduo':stub})
    for archive in sd.glob('*.zip'):
        dest = sd/'ports' if 'PortMaster' in archive.name else sd
        with ZipFile(archive) as z:
            z.extractall(dest)
            for entry in z.infolist():
                if entry.external_attr >> 16 & 0o111 and not entry.is_dir():
                    (dest/entry.filename).chmod(0o755)
    rom = sd/'Roms/GBADuo (GBAD)/a b#1.gba'
    rom.touch()
    gba = sd/'Roms/Nintendo (GBA)'
    gba.mkdir()
    (sd/'Roms/Nintendo (NDS)').mkdir()
    for command, arg in [('Tools/tg5040/GBADuo.pak/launch.sh',[]),
                         ('Emus/tg5040/GBAD.pak/launch.sh',[str(rom)]),
                         ('Apps/GBADuo/launch.sh',[]), ('ports/GBADuo.sh',[])]:
        pm = command.startswith('ports/')
        env = dict(PATH=os.environ['PATH'], REPORT=str(sd/'report'), HOME=str(sd))
        result = subprocess.run([sd/command,*arg],env=env,timeout=10)
        assert result.returncode == 7, command
        profile, video, paths, *args = (sd/'report').read_text().splitlines()
        assert profile == ('portmaster' if pm else 'trimui') and video == 'firmware'
        data = sd/('ports/gbaduo/data' if pm else 'Saves/GBADuo')
        assert args == ['--fullscreen','--save-dir',str(data)]+(['--rom',*arg] if arg else [])
        if not arg:
            assert str(gba) in paths.split(':') and '(NDS)' not in paths
        assert (data/'launch.log').exists()
