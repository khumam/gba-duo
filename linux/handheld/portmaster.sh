#!/bin/bash
ports=$(cd "$(dirname "$0")" && pwd)
for controlfolder in "${XDG_DATA_HOME:-$HOME/.local/share}/PortMaster" /opt/system/Tools/PortMaster /opt/tools/PortMaster "$ports/PortMaster" /roms/ports/PortMaster; do
    if [[ -f "$controlfolder/control.txt" ]]; then
        source "$controlfolder/control.txt"
        get_controls
        break
    fi
done
export GBADUO_HANDHELD=portmaster
export GBADUO_SD="${ports%/*}"
export GBADUO_DATA="$ports/gbaduo/data"
export GBADUO_ROMS="${GBADUO_ROMS:-$ports/gbaduo/roms}"
export SDL_GAMECONTROLLERCONFIG="${sdl_controllerconfig:-$SDL_GAMECONTROLLERCONFIG}"
"$ports/gbaduo/launch.sh" "$@" &
pid=$!
trap 'kill -TERM "$pid" 2>/dev/null' TERM INT HUP
trap 'kill -USR1 "$pid" 2>/dev/null' USR1
trap 'kill -USR2 "$pid" 2>/dev/null' USR2
while true; do
    wait "$pid"
    status=$?
    kill -0 "$pid" 2>/dev/null || break
done
if declare -F pm_finish >/dev/null; then pm_finish; fi
exit "$status"
