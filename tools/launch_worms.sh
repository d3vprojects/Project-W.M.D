#!/usr/bin/env bash
set -euo pipefail

GAME_DIR="/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD"
MOD_DLL="$HOME/ProjectWMD/build/dinput8.dll"

# Auto-deploy latest compiled dinput8.dll if present
if [[ -f "$MOD_DLL" ]]; then
    cp -f "$MOD_DLL" "$GAME_DIR/dinput8.dll"
fi

# Launch official Steam Worms W.M.D (ensure Steam Launch Options has: WINEDLLOVERRIDES="dinput8=n,b" %command% /NOMOVIES)
exec steam "steam://rungameid/327030"
