"""Native ARM64 smoke test for our packaged ZIPs, with a real ROM and a dummy SDL2 driver."""
import os
import shutil
import signal
import sys
import subprocess
import tempfile
import time
from pathlib import Path
from zipfile import ZipFile


def wait_for(predicate, proc, message):
    for _ in range(120):
        if proc.poll() is not None:
            raise RuntimeError(f'{message}, exited {proc.returncode}')
        if predicate():
            return
        time.sleep(.05)
    raise TimeoutError(message)


def test(archive, rom, root):
    pm = 'PortMaster' in archive.name
    nextui = 'NextUI' in archive.name
    dest = root/'ports' if pm else root
    with ZipFile(archive) as z:
        z.extractall(dest)
        for entry in z.infolist():
            if not entry.is_dir() and (entry.external_attr >> 16) & 0o111:
                (dest/entry.filename).chmod(0o755)
    cmd = dest/('GBADuo.sh' if pm else 'Emus/tg5040/GBAD.pak/launch.sh' if nextui else 'Apps/GBADuo/launch.sh')
    data = root/('ports/gbaduo/data' if pm else 'Saves/GBADuo')
    data.mkdir(parents=True)
    (data/'preferences-v1').write_text('"autoSave" "1"\n')
    env = dict(os.environ,SDL_VIDEODRIVER='dummy',SDL_AUDIO_DRIVER='dummy',LANG='C',HOME=str(root))
    game = root/'Roms/Nintendo (GBA)'/rom.name
    game.parent.mkdir(parents=True)
    shutil.copyfile(rom,game)
    launcher = root/'Tools/tg5040/GBADuo.pak/launch.sh' if nextui else cmd
    index = data/'rom-index-v1'
    proc = subprocess.Popen([launcher],env=env,start_new_session=True)
    try:
        wait_for(lambda: index.exists() and rom.name in index.read_text(),proc,'Shelf scan')
        proc.terminate()
        assert proc.wait(timeout=8) in (0,143)
        assert (data/'library-v1').is_file()
    finally:
        if proc.poll() is None:
            os.killpg(proc.pid,signal.SIGKILL)
            proc.wait()
    proc = subprocess.Popen([cmd,game],env=env,start_new_session=True)
    try:
        log = data/'launch.log'
        wait_for(lambda: log.exists() and 'Save: ' in log.read_text(errors='replace'),proc,'boot')
        time.sleep(1)
        proc.send_signal(signal.SIGUSR1)
        wait_for(lambda: any(data.glob('*.auto')),proc,'suspend save')
        state = next(data.glob('*.auto'))
        before = state.read_bytes()
        assert before
        proc.send_signal(signal.SIGUSR2)
        time.sleep(1)
        proc.terminate()
        assert proc.wait(timeout=8) in (0,143)
        assert state.read_bytes() != before, 'game did not advance after resume'
        output = log.read_text(errors='replace')
        assert 'Audio disabled' not in output and 'GBA BIOS: SWI' not in output
        print(archive.name, 'Shelf scan, boot, suspend, resume and exit OK')
    except BaseException:
        if log.exists():
            print(log.read_text(errors='replace')[-1500:])
        raise
    finally:
        if proc.poll() is None:
            os.killpg(proc.pid,signal.SIGKILL)
            proc.wait()


for target in ('NextUI-NXRedux','CrossMix','PortMaster'):
    with tempfile.TemporaryDirectory(prefix='SD card ') as sd:
        test(Path(sys.argv[1])/f'GBADuo-{target}-aarch64.zip',Path(sys.argv[2]).resolve(),Path(sd))
