#!/bin/bash
# Compiles the game code. Refuses while someone is playing this copy of the project: macOS kills a program whose files are
# replaced under it. A game running from another checkout or worktree has its own files and is left alone.
source "$(dirname "$0")/env.sh"
if ps -axo command | grep -E "^/.*/MacOS/UnrealEditor " | grep -F "$ROOT/SnowGroom.uproject" | grep -vq RenderOffscreen; then
	echo "The game is open - not rebuilding, that would close it. Save and quit first."
	exit 3
fi
"$UE/Engine/Build/BatchFiles/Mac/Build.sh" SnowGroomEditor Mac Development "$ROOT/SnowGroom.uproject" -waitmutex > /tmp/sg_build.log 2>&1
grep -E "error:|error |Result:" /tmp/sg_build.log | sort -u | head -30
grep -q "Result: Succeeded" /tmp/sg_build.log
