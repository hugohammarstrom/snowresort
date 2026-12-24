#!/bin/bash
# Two headless games on this machine, one visiting the other over a real connection. Checks that both end up with the same hill.
# "nettest.sh title" checks instead what happens when nobody answers.
# "nettest.sh ride" checks that they can drive each other's machines, ski behind each other, and hear and see each other work.
# "nettest.sh ride3" is the same between two guests, with the host looking on.
# "nettest.sh rink" checks a rink that both plan, flood, clear and skate on, and a horse.
# Extra arguments go to both games, e.g. -PktLag=80 -PktLoss=2. PORT and NAME let several run side by side.
source "$(dirname "$0")/env.sh"
MODE=()
if [ "$1" = ride ]; then MODE=(-NetRide); shift; PORT=${PORT:-7793}; NAME=${NAME:-ride}; fi
CORDUROY=500
if [ "$1" = rink ]; then MODE=(-NetRink); CORDUROY=0; shift; PORT=${PORT:-7797}; NAME=${NAME:-rink}; fi
THIRD=
if [ "$1" = ride3 ]; then MODE=(-NetRide -NetThird); THIRD=1; shift; PORT=${PORT:-7795}; NAME=${NAME:-ride3}; fi
PORT=${PORT:-7791}
NAME=${NAME:-plain}
OUT="$ROOT/Saved/NetTest/$NAME"
EXTRA=("$@" "${MODE[@]}")
rm -f "$OUT/host.txt" "$OUT/guest.txt" "$OUT/host.log" "$OUT/guest.log" "$OUT/lead.log" "$OUT"/*.met*
mkdir -p "$OUT"
play() { "$EDITOR" "$ROOT/SnowGroom.uproject" "${@:2}" "${EXTRA[@]}" -NetOut="$NAME" -game -NetTest="$1" -RenderOffscreen -ResX=1280 -ResY=720 -windowed -ForceRes \
	-unattended -nocrashreports -nosplash -nosound -abslog="$OUT/$1.log" > /dev/null 2>&1; }
if [ "$1" = title ]; then
	# A visit that fails. Started like any game, on a site of its own.
	EXTRA=(-Title); play title
	grep -aoE "TEST .*|NET .*|Fatal.*|Assertion.*" "$OUT/title.log"
	! grep -aqE "TEST .*FAILED|Fatal|Assertion" "$OUT/title.log" && grep -aq "TEST done" "$OUT/title.log"
	exit
fi
play host -HostPort="$PORT" & HOST=$!
for _ in $(seq 90); do grep -q "NETTEST listening" "$OUT/host.log" 2>/dev/null && break; kill -0 $HOST 2>/dev/null || break; sleep 1; done
WHO="host guest"
if [ $THIRD ]; then
	WHO="host lead guest"
	play lead "127.0.0.1:$PORT" & LEAD=$!
	for _ in $(seq 60); do grep -q "NET arrived" "$OUT/lead.log" 2>/dev/null && break; kill -0 $LEAD 2>/dev/null || break; sleep 1; done
fi
play guest "127.0.0.1:$PORT" & GUEST=$!
wait $HOST $LEAD $GUEST
for W in $WHO; do grep -aoE "TEST .*|NET(TEST)? .*|Fatal.*|Assertion.*|Ensure condition.*|Closing a connection.*" "$OUT/$W.log" | sed "s/^/$W: /"; done
python3 - "$OUT/host.txt" "$OUT/guest.txt" "$CORDUROY" <<'PY'
import sys
def read(p):
    snow, things = {}, []
    for l in open(p):
        f = l.split()
        if f[0] == 'S': snow[f[1], f[2]] = tuple(map(float, f[3:]))
        else: things.append(l.strip())
    return snow, things
try: (a, ta), (b, tb) = map(read, sys.argv[1:3])
except OSError as e: sys.exit(f'TEST both games finish: FAILED ({e})')
both = a.keys() & b.keys()   # each looks round where it sees the machines, to within a cell or two
d = sorted(abs(a[k][0] - b[k][0]) for k in both)
g = sum(abs(a[k][1] - b[k][1]) > 0.02 for k in both)
groomed = sum(a[k][1] > .5 for k in both)
print(f'snow heights differ by at most {d[-1]*1000:.1f} mm, 99.9% within {d[int(len(d)*.999)]*1000:.1f} mm; corduroy differs in {g} of {len(d)} cells; {groomed} groomed')
ok = len(both) > 0.95 * len(a) and groomed >= int(sys.argv[3]) and d[-1] < 0.01 and g < len(d) * 0.001
print('TEST both have the same snow:', 'OK' if ok else 'FAILED')
same = ta == tb
print('TEST both have the same things:', 'OK' if same else 'FAILED')
if not same: print('\n'.join(['host only: ' + t for t in ta if t not in tb] + ['guest only: ' + t for t in tb if t not in ta]))
sys.exit(not (ok and same))
PY
SAME=$?
[ $SAME = 0 ] || exit 1
for W in $WHO; do ! grep -aqE "TEST .*FAILED|Fatal|Assertion" "$OUT/$W.log" && grep -aq "TEST done" "$OUT/$W.log" || exit 1; done
