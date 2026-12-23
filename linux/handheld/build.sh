#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cd "${1:?build directory with sdl.tar.gz}"
strip=aarch64-linux-gnu-strip
if [ -n "${NEXTUI_TOOLCHAIN:-}" ]; then
    strip=$NEXTUI_TOOLCHAIN/bin/aarch64-nextui-linux-gnu-strip
    if [ ! -d sysroot ] && [ -z "${BRICK_SYSROOT:-}" ]; then
        cp -a "$NEXTUI_TOOLCHAIN/aarch64-nextui-linux-gnu/libc" sysroot
    fi
fi
export BRICK_SYSROOT=${BRICK_SYSROOT:-$PWD/sysroot}
echo 'f87be7b4dec66db4098e9c167b2aa34e2ca10aeb5443bdde95ae03185ed513e0  sdl.tar.gz' | sha256sum -c -
if [ ! -d SDL3-3.2.10 ]; then tar xzf sdl.tar.gz; fi
configure() {
    cmake -DCMAKE_TOOLCHAIN_FILE="$here/aarch64.cmake" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_SKIP_RPATH=ON -DCMAKE_INSTALL_PREFIX=/usr "$@"
}
export CMAKE_BUILD_PARALLEL_LEVEL=${JOBS:-4}
configure -S SDL3-3.2.10 -B sdl -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_KMSDRM=OFF \
    -DSDL_UNIX_CONSOLE_BUILD=ON -DSDL_ALSA=ON -DSDL_ALSA_SHARED=ON -DSDL_TEST_LIBRARY=OFF
cmake --build sdl
DESTDIR="$BRICK_SYSROOT" cmake --install sdl
# Resolve C++ symbols against the target first. Newer GCC may additionally
# emit compiler helpers such as __cxa_call_terminate from its own libsupc++.
set --
if [ -z "${NEXTUI_TOOLCHAIN:-}" ]; then
    support=$(aarch64-linux-gnu-g++ -print-file-name=libsupc++.a)
    test -f "$support"
    set -- "-DCMAKE_CXX_STANDARD_LIBRARIES=-lstdc++ $support"
fi
configure -S "$here/.." -B game -DGBADUO_SLANG=OFF -DBUILD_TESTING=OFF "$@"
cmake --build game --target gbaduo
"$strip" game/gbaduo
