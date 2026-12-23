#!/bin/bash
source "$(dirname "$0")/env.sh"
"$UE/Engine/Binaries/Mac/UnrealEditor-Cmd" "$ROOT/SnowGroom.uproject" -run=pythonscript -script="$ROOT/Tools/build_content.py" -AllowCommandletRendering -unattended -nosplash -stdout | grep -E "LogPython|rror|CONTENT"
