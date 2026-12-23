#!/bin/bash
# Builds if needed, then plays. Extra arguments go to the game, e.g. ./play.sh -fullscreen
source "$(dirname "$0")/Tools/env.sh"
"$ROOT/Tools/build.sh" || exit 1
[ -f "$ROOT/Content/Materials/PP_Toon.uasset" ] || "$ROOT/Tools/build_content.sh"
exec "$EDITOR" "$ROOT/SnowGroom.uproject" -game -windowed -ForceRes -ResX=1920 -ResY=1080 "$@"
