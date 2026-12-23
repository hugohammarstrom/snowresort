#!/bin/bash
# Presses real keys in a headless game and checks the results, including save and load. Uses its own save file.
source "$(dirname "$0")/env.sh"
caffeinate -i "$EDITOR" "$ROOT/SnowGroom.uproject" -game -GroomTest -RenderOffscreen -ResX=1280 -ResY=720 -windowed -ForceRes \
	-UseFixedTimeStep -FPS=30 -unattended -nocrashreports -nosplash -nosound -stdout > /tmp/sg_test.log 2>&1
grep -oE "TEST .*|Fatal.*|Assertion.*" /tmp/sg_test.log
! grep -qE "TEST .*FAILED|Fatal|Assertion" /tmp/sg_test.log && grep -q "TEST done" /tmp/sg_test.log
