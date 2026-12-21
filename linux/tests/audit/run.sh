#!/bin/sh
# Run after building the pack_live target. Arguments: CMake build, companion checkout, empty results directory.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
cd "$1"
flags=CMakeFiles/pack_live.dir/flags.make
# Reuse the exact SDL, mGBA and Lua link settings from the tested player.
c++ -std=c++17 -O2 $(sed -En 's/^CXX_(DEFINES|INCLUDES) = //p' "$flags") "$here/cartridge.cpp" -o audit-cartridge $(sed 's/.* -o pack_live  *//' CMakeFiles/pack_live.dir/link.txt)
python3 "$here/${AUDIT_MODE:-matrix}.py" "$repo" "$out"
