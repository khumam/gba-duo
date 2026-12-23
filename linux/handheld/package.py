"""Build SD-card ZIPs from the target sysroot, without executing target code."""
import argparse
import json
import os
import re
import shutil
import subprocess
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
HOST = re.compile(r'^(ld-linux-aarch64|lib(c|m|pthread|rt|dl|resolv|util|anl))\.so\.')


def inspect(path):
    tool = shutil.which('readelf') or 'llvm-readelf'
    info = subprocess.check_output([tool, '-WhdV', path], text=True, env=dict(os.environ, LC_ALL='C'))
    versions = [tuple(map(int, v.split('.'))) for v in re.findall(r'GLIBC_([\d.]+)', info)]
    version = max(versions, default=(0, 0))
    if not re.search(r'Machine:\s+AArch64', info) or version > (2, 33) or 'GLIBC_PRIVATE' in info:
        raise ValueError(f'{path}: expected AArch64 GLIBC <= 2.33, found {version}')
    if re.search(r'\((RUNPATH|RPATH)\)',info):
        raise ValueError(f'{path}: unexpected build path')
    return re.findall(r'\(NEEDED\).*?\[(.*?)\]', info), version


def runtime(build, root):
    files = {'gbaduo': build/'game/gbaduo', 'licenses/GBADuo': ROOT/'LICENSE',
             'licenses/SDL3': build/'SDL3-3.2.10/LICENSE.txt'}
    files['licenses/mGBA.txt'] = ROOT/'engine/mgba/LICENSE'
    files['licenses/rcheevos.txt'] = ROOT/'engine/rcheevos/LICENSE'
    files['licenses/lua.html'] = ROOT/'engine/lua/doc/readme.html'
    for notice in (ROOT/'app/src/main/assets/licenses').glob('*.txt'):
        files['licenses/'+notice.name] = notice
    for folder in ('fonts', 'lang'):
        paths = [p for p in (build/'game'/folder).rglob('*') if p.is_file()]
        if not paths:
            raise ValueError('Missing '+folder)
        files.update({str(p.relative_to(build/'game')): p for p in paths})
    for copyright in (root/'usr/share/doc').glob('*/copyright'):
        if copyright.is_file():
            files['licenses/'+copyright.parent.name+'.txt'] = copyright
    pending = [files['gbaduo']]
    maximum = (0, 0)
    while pending:
        deps, version = inspect(pending.pop())
        maximum = max(maximum, version)
        for name in deps:
            key = 'lib/'+name
            if HOST.match(name) or key in files:
                continue
            if '/' in name:
                raise ValueError(name)
            for folder in ('usr/lib/aarch64-linux-gnu', 'lib/aarch64-linux-gnu', 'usr/lib', 'lib'):
                lib = root/folder/name
                if lib.is_file() and root.resolve() in lib.resolve().parents:
                    files[key] = lib
                    pending.append(lib)
                    break
            else:
                raise FileNotFoundError(name)
    print('Maximum GLIBC', '.'.join(map(str, maximum)))
    return files


def package(out, files):
    out.mkdir(parents=True, exist_ok=True)
    for target, folder in [('NextUI-NXRedux','Tools/tg5040/GBADuo.pak'),
                           ('CrossMix','Apps/GBADuo'), ('PortMaster','gbaduo')]:
        path = out/f'GBADuo-{target}-aarch64.zip'
        with ZipFile(path.with_suffix('.tmp'), 'w', ZIP_DEFLATED, compresslevel=3) as z:
            for name, src in files.items():
                z.write(src, folder+'/'+name)
            z.write(HERE/'launch.sh', folder+'/launch.sh')
            z.write(ROOT/'app/src/main/res/mipmap-xxxhdpi/ic_launcher.png', folder+'/icon.png')
            z.writestr(folder+'/roms/', b'')
            if target == 'NextUI-NXRedux':
                z.write(HERE/'launch.sh','Emus/tg5040/GBAD.pak/launch.sh')
                z.writestr('Roms/GBADuo (GBAD)/', b'')
            elif target == 'CrossMix':
                z.writestr(folder+'/config.json',json.dumps(dict(label='GBADuo', icon='icon.png',
                    iconsel='icon.png', launch='launch.sh', description='GB, GBC and GBA with Companion Packs')))
            else:
                z.write(HERE/'portmaster.sh','GBADuo.sh')
        path.with_suffix('.tmp').replace(path)
        print(path)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('build', type=Path)
    ap.add_argument('--sysroot', type=Path)
    args = ap.parse_args()
    package(args.build/'dist', runtime(args.build, args.sysroot or args.build/'sysroot'))
