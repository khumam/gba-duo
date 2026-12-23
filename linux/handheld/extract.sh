#!/bin/sh
set -eu
root=${1:?target sysroot}
debs=${2:?apt archive directory}
mkdir -p "$root"
for deb in "$debs"/*.deb; do dpkg-deb -x "$deb" "$root"; done
python3 - "$root" <<'PY'
from pathlib import Path
import os,sys
root = Path(sys.argv[1])
for p in root.rglob('*'):
    if p.is_symlink() and os.readlink(p).startswith('/'):
        target = root / os.readlink(p)[1:]
        p.unlink()
        p.symlink_to(os.path.relpath(target,p.parent))
PY
