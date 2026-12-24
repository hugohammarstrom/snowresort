#!/bin/bash
# Scripted drive, rendered offscreen: screenshots in Saved/Shots plus simulation checks. Never touches the player's save.
source "$(dirname "$0")/env.sh"
case " $* " in *" -Ruts "*) rm -f "$ROOT"/Saved/Shots/1*.png;; *" -Ui "*) rm -f "$ROOT"/Saved/Shots/8*.png;; *" -Lifts "*) rm -f "$ROOT"/Saved/Shots/a*.png;; *" -Rink "*) rm -f "$ROOT"/Saved/Shots/9[012]*.png;; *" -Skate "*) rm -f "$ROOT"/Saved/Shots/9[3-8]*.png;; *" -Skijor "*) rm -f "$ROOT"/Saved/Shots/7[789abc]*.png;; *" -Ski "*) rm -f "$ROOT"/Saved/Shots/7*.png;; *" -Sled "*) rm -f "$ROOT"/Saved/Shots/6*.png;; *" -Gear "*) rm -f "$ROOT"/Saved/Shots/5*.png;; *" -Stakes "*) rm -f "$ROOT"/Saved/Shots/4*.png;; *" -Jump "*) rm -f "$ROOT"/Saved/Shots/3*.png;; *" -Plow "*) rm -f "$ROOT"/Saved/Shots/2*.png;; *) rm -f "$ROOT"/Saved/Shots/0*.png;; esac
caffeinate -i "$EDITOR" "$ROOT/SnowGroom.uproject" -game -GroomDemo -RenderOffscreen -ResX=1920 -ResY=1080 -windowed -ForceRes \
	-UseFixedTimeStep -FPS=30 -unattended -nocrashreports -nosplash -nosound -abslog=/tmp/sg_demo.log "$@" > /dev/null 2>&1
grep -E "DEMO|Mountain built|Scenery:|Ensure|Failed to compile|Fatal|Assertion" /tmp/sg_demo.log | cut -c1-260 | sort -u | head -40
ls "$ROOT/Saved/Shots" 2>/dev/null
