"""Package an installed Linux build on its target architecture."""
from pathlib import Path
import argparse
import hashlib
import platform
import shutil
import subprocess
import tempfile
import tarfile

ROOT = Path(__file__).resolve().parents[1]
ARCH = platform.machine()
# Keep the host's libc, graphics dispatch and drivers.
HOST = ("libc.so.", "libm.so.", "libdl.so.", "librt.so.", "libpthread.so.", "libresolv.so.",
        "libEGL.so.", "libGLESv2.so.", "libGLdispatch.so.", "libGLX.so.", "libGL.so.",
        "libdrm.so.", "libgbm.so.", "libwayland-", "libX11.so.", "libxcb.so.")
LAUNCH = """#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export LD_LIBRARY_PATH="$base/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$base/usr/bin/gbaduo" "$@"
"""
DESKTOP = Path(__file__).with_name("gbaduo.desktop").read_text()


def stage(root, prefix):
    folder = root / "usr/bin"
    folder.mkdir(parents=True)
    binary = folder / "gbaduo"
    shutil.copy2(prefix / "bin/gbaduo", binary)
    shutil.copytree(prefix / "bin/fonts", folder / "fonts")
    shutil.copytree(prefix / "bin/lang", folder / "lang")
    libs = root / "usr/lib"
    libs.mkdir()
    licenses = root / "usr/share/doc"
    licenses.mkdir(parents=True)
    shutil.copy2(ROOT / "LICENSE", licenses / "GBADuo-LICENSE")
    dependencies = subprocess.check_output(["ldd", binary], text=True)
    if "not found" in dependencies:
        raise RuntimeError(dependencies)
    for line in dependencies.splitlines():
        words = line.split()
        if len(words) < 3 or words[1] != "=>" or words[0].startswith(HOST):
            continue
        lib = Path(words[2]).resolve(strict=True)
        shutil.copy2(lib, libs / words[0])
        if shutil.which("dpkg-query"):
            owner = subprocess.run(["dpkg-query", "-S", lib], capture_output=True, text=True)
            package = owner.stdout.partition(":")[0]
            notice = Path("/usr/share/doc") / package / "copyright"
            if package and notice.is_file():
                shutil.copy2(notice, licenses / (package + "-copyright"))
    shutil.copy2(ROOT / "app/src/main/res/mipmap-xxxhdpi/ic_launcher.png", root / "gbaduo.png")
    (root / ".DirIcon").symlink_to("gbaduo.png")
    (root / "gbaduo.desktop").write_text(DESKTOP)
    (root / "AppRun").write_text(LAUNCH)
    (root / "AppRun").chmod(0o755)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path, help="cmake --install prefix")
    parser.add_argument("--runtime", type=Path, help="AppImage type 2 runtime of the target architecture")
    parser.add_argument("--runtime-sha256", help="SHA-256 from the AppImage release metadata")
    parser.add_argument("--mksquashfs", default="mksquashfs")
    args = parser.parse_args()
    if ARCH not in ("aarch64", "x86_64"):
        parser.error("Expected a native ARM64 or x86-64 build")
    prefix = args.prefix.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "AppDir"
        stage(root, prefix)
        outputs = []
        if args.runtime:
            runtime = args.runtime.read_bytes()
            if hashlib.sha256(runtime).hexdigest() != args.runtime_sha256:
                parser.error("AppImage runtime checksum mismatch")
            header = (prefix / "bin/gbaduo").read_bytes()[:20]
            if runtime[8:11] != b"AI\2" or runtime[18:20] != header[18:20]:
                parser.error("Wrong runtime type or architecture")
            image = prefix / f"GBADuo-{ARCH}.AppImage"
            squash = Path(tmp) / "app.squashfs"
            subprocess.run([args.mksquashfs, root, squash, "-noappend", "-root-owned", "-no-progress",
                            "-processors", "2", "-comp", "gzip"], check=True)
            with image.open("wb") as output, squash.open("rb") as data:
                output.write(runtime)
                shutil.copyfileobj(data, output)
            image.chmod(0o755)
            outputs.append(image)
        launcher = root / "GBADuo.sh"
        launcher.write_text(LAUNCH.replace('"$base/usr/bin/gbaduo" "$@"', '"$base/usr/bin/gbaduo" --fullscreen "$@"'))
        launcher.chmod(0o755)
        archive = prefix / f"GBADuo-handheld-{ARCH}.tar.gz"
        with tarfile.open(archive, "w:gz") as out:
            out.add(root, arcname="GBADuo")
        outputs.append(archive)
        for file in outputs:
            checksum = hashlib.sha256(file.read_bytes()).hexdigest()
            file.with_name(file.name + ".sha256").write_text(f"{checksum}  {file.name}\n")
            print(file, checksum)


if __name__ == "__main__":
    main()
