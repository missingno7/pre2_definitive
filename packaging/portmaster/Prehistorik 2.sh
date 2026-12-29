#!/bin/bash
# Start on a handheld with PortMaster (docs/PLATFORMS.md).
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
source "$controlfolder/control.txt"
[ -f "$controlfolder/mod_${CFW_NAME}.txt" ] && source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/prehistorik2"
cd "$GAMEDIR" || exit 1
exec > >(tee "$GAMEDIR/log.txt") 2>&1
mkdir -p "$GAMEDIR/conf"
export PRE2_GAME_DATA="$GAMEDIR/gamedata"
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"

$ESUDO chmod +x "$GAMEDIR/pre2_definitive"
$GPTOKEYB "pre2_definitive" &    # only for the keys that end a port; the program reads the controls itself
pm_platform_helper "$GAMEDIR/pre2_definitive"
"$GAMEDIR/pre2_definitive" --handheld --settings "$GAMEDIR/conf/settings.json"
pm_finish
