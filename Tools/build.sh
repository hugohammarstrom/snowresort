#!/bin/bash
# Compiles the game code. Refuses while someone is playing: macOS kills a program whose files are replaced under it.
source "$(dirname "$0")/env.sh"
if ps -axo command | grep -E "^/.*/MacOS/UnrealEditor .*SnowGroom" | grep -vq RenderOffscreen; then
	echo "The game is open - not rebuilding, that would close it. Save and quit first."
	exit 3
fi
"$UE/Engine/Build/BatchFiles/Mac/Build.sh" SnowGroomEditor Mac Development "$ROOT/SnowGroom.uproject" -waitmutex > /tmp/sg_build.log 2>&1
grep -E "error:|error |Result:" /tmp/sg_build.log | sort -u | head -30
grep -q "Result: Succeeded" /tmp/sg_build.log
