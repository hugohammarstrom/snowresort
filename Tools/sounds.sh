#!/bin/bash
# Renders the engine sounds to Saved/Sounds and prints measurements. Needs no game build.
# Extra argument pairs play back tapes: record one with Tools/demo.sh -Work -SoundTape=work, then Tools/sounds.sh Saved/Sounds/work.txt work
source "$(dirname "$0")/env.sh"
mkdir -p "$ROOT/Saved/Sounds"
clang++ -std=c++17 -O2 "$ROOT/Tools/sound/render.cpp" -o /tmp/sg_sounds && /tmp/sg_sounds "$ROOT/Saved/Sounds" "$@"
