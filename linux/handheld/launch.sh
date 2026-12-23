#!/bin/sh
set -eu
umask 077
base=$(CDPATH= cd "$(dirname "$0")" && pwd)
case "$base" in
    */Emus/tg5040/GBAD.pak)
        [ -f "${1:-}" ] || exit 2
        base="$base/../../../Tools/tg5040/GBADuo.pak"
        base=$(CDPATH= cd "$base" && pwd) ;;
esac
case "$base" in
    */Tools/tg5040/*) sd=${base%/Tools/tg5040/*} ;;
    */Apps/*) sd=${base%/Apps/*} ;;
    *) sd=${GBADUO_SD:-$base} ;;
esac
export GBADUO_HANDHELD=${GBADUO_HANDHELD:-trimui}
export GBADUO_VIDEO=${GBADUO_VIDEO:-firmware}
export SDL_AUDIO_DRIVER=${SDL_AUDIO_DRIVER:-${SDL_AUDIODRIVER:-alsa}}
data=${GBADUO_DATA:-$sd/Saves/GBADuo}
mkdir -p "$data"
if [ -f "$data/launch.log" ] && [ "$(wc -c <"$data/launch.log")" -gt 1048576 ]; then
    mv -f "$data/launch.log" "$data/launch.previous.log"
fi
exec >>"$data/launch.log" 2>&1
if [ -f "$data/gamecontrollerdb.txt" ]; then
    export GBADUO_CONTROLLER_DB="$data/gamecontrollerdb.txt"
fi
if [ "$#" = 0 ]; then
    paths=
    for dir in "$sd"/Roms/* "$sd"/roms/* "$sd"/gb "$sd"/gbc "$sd"/gba "${GBADUO_ROMS:-$base/roms}"; do
        [ -d "$dir" ] || continue
        case "${dir##*/}" in
            GB|gb|GBC|gbc|GBA|gba|*' (GB)'|*' (GBC)'|*' (GBA)'|*' (GBAD)'|roms) ;;
            *) [ "$dir" = "${GBADUO_ROMS:-}" ] || continue ;;
        esac
        paths="$paths${paths:+:}$dir"
    done
    export GBADUO_ROM_DIRS=$paths
else
    set -- --rom "$1"
fi
cpu=/sys/devices/system/cpu/cpu0/cpufreq
profile="$sd/System/usr/trimui/scripts/cpufreq.sh"
restore() {
    echo "$governor" >"$cpu/scaling_governor" || :
    echo "$minimum" >"$cpu/scaling_min_freq" || :
    echo "$maximum" >"$cpu/scaling_max_freq" || :
    echo "$minimum" >"$cpu/scaling_min_freq" || :
}
if [ "${GBADUO_CPU:-keep}" = performance ] && [ -x "$profile" ] && [ -w "$cpu/scaling_governor" ]; then
    governor=$(cat "$cpu/scaling_governor")
    minimum=$(cat "$cpu/scaling_min_freq")
    maximum=$(cat "$cpu/scaling_max_freq")
    trap restore EXIT
    "$profile" ondemand 5 8 || echo "CPU profile unavailable"
fi
child=
trap 'if [ -n "$child" ]; then kill -TERM "$child" 2>/dev/null || :; wait "$child" || :; fi; exit 143' TERM INT HUP
trap 'if [ -n "$child" ]; then kill -USR1 "$child" || :; fi' USR1
trap 'if [ -n "$child" ]; then kill -USR2 "$child" || :; fi' USR2
LD_LIBRARY_PATH="$base/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    "$base/gbaduo" --fullscreen --save-dir "$data" "$@" &
child=$!
while :; do
    status=0
    wait "$child" || status=$?
    kill -0 "$child" 2>/dev/null || break
done
exit "$status"
