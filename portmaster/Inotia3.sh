#!/bin/bash
# PortMaster launch script for Inotia 3 (Anbernic RG DS Plus + BananaOS)

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

[ -f "${controlfolder}/control.txt" ] && source "${controlfolder}/control.txt"
[ -f "${controlfolder}/device_info.txt" ] && source "${controlfolder}/device_info.txt"

GAMEDIR="/$directory/ports/inotia3"
if [ ! -d "$GAMEDIR" ]; then
  GAMEDIR="$(cd "$(dirname "$0")" && pwd)/inotia3"
fi

cd "$GAMEDIR" || exit 1

[ -n "$sdl_controllerconfig" ] && export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
[ -f "$controlfolder/gamecontrollerdb.txt" ] && export SDL_GAMECONTROLLERCONFIG_FILE="$controlfolder/gamecontrollerdb.txt"
export INOTIA3_RES_DIR="$GAMEDIR/game_res"
export INOTIA3_HLE_DIR="$GAMEDIR/hle"
export INOTIA3_SAVE_DIR="$GAMEDIR/saves"
export LD_LIBRARY_PATH="$GAMEDIR/libs.aarch64:$LD_LIBRARY_PATH"

mkdir -p "$INOTIA3_SAVE_DIR"

exec > "$GAMEDIR/log.txt" 2>&1

chmod +x "$GAMEDIR/inotia3_rgds.aarch64" 2>/dev/null || true

if [ -x "$GAMEDIR/inotia3_rgds.aarch64" ]; then
  ./inotia3_rgds.aarch64 "$INOTIA3_RES_DIR" "$INOTIA3_HLE_DIR" "$INOTIA3_SAVE_DIR"
else
  echo "Binary missing: $GAMEDIR/inotia3_rgds.aarch64"
  exit 1
fi

type pm_finish >/dev/null 2>&1 && pm_finish
