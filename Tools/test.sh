#!/bin/bash
# Presses real keys in a headless game and checks the results, including save and load. Uses its own save file.
# The rink and the lifts are tested in games of their own, at the same time.
source "$(dirname "$0")/env.sh"
run()
{
	local log=$1; shift
	caffeinate -i "$EDITOR" "$ROOT/SnowGroom.uproject" -game -GroomTest -RenderOffscreen -ResX=1280 -ResY=720 -windowed -ForceRes \
		-UseFixedTimeStep -FPS=30 -unattended -nocrashreports -nosplash -nosound -abslog=$log "$@" > /dev/null 2>&1
}
rm -f /tmp/sg_test.log /tmp/sg_test_rink.log /tmp/sg_test_lifts.log
run /tmp/sg_test.log & run /tmp/sg_test_rink.log -Rink & run /tmp/sg_test_lifts.log -Lifts & wait
ok=0
for log in /tmp/sg_test.log /tmp/sg_test_rink.log /tmp/sg_test_lifts.log; do
	grep -oE "TEST .*|Fatal.*|Assertion.*" $log
	grep -qE "TEST .*FAILED|Fatal|Assertion" $log && ok=1
	grep -q "TEST done" $log || ok=1
done
exit $ok
