"""Prints the longest pauses in an Unreal log: python3 -I Tools/log_gaps.py <log>"""
import datetime, re, sys

prev, last, rows = None, "", []
for line in open(sys.argv[1], errors="ignore"):
    m = re.match(r"\[(\d{4}\.\d\d\.\d\d-\d\d\.\d\d\.\d\d):(\d+)\]", line)
    if not m:
        continue
    t = datetime.datetime.strptime(m[1], "%Y.%m.%d-%H.%M.%S").timestamp() + int(m[2]) / 1000
    if prev and t - prev > 1:
        rows.append((t - prev, last, line))
    prev, last = t, line
for gap, a, b in sorted(rows, reverse=True)[:6]:
    print(f"{gap:.1f}s\n  {a.strip()[:220]}\n  {b.strip()[:220]}")
