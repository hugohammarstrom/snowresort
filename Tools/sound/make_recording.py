#!/usr/bin/env python3
"""Turns the recordings in Tools/sound/rec into Content/Sounds/*.bin: the sound, and for every 50 ms the engine speed, how hard it works and its level.
Needs ffmpeg and numpy. Put an original there as .wav to use it instead of the mp3 preview."""
import os, struct
import numpy as np, subprocess
def load(p,r):
    return np.frombuffer(subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-ac','1','-ar',str(r),'-f','f32le','-'],capture_output=True).stdout,np.float32).astype(float)
def track(p,lo=7.,hi=22.):
    r=1500; x=load(p,r); n=1500; hop=75   # 1 s window, 50 ms steps
    w=np.hanning(n); fr=np.arange(0,len(x)-n,hop)
    S=np.array([np.abs(np.fft.rfft(x[i:i+n]*w,8*n)) for i in fr]); f=np.fft.rfftfreq(8*n,1/r)
    L=np.log(S+1e-4*S.max()); L-=np.apply_along_axis(lambda v:np.convolve(v,np.ones(401)/401,'same'),1,L)
    c=np.arange(lo,hi,.04); sc=np.zeros((len(fr),len(c)))
    for j,f0 in enumerate(c):
        h=np.arange(2,31)*f0; h=h[h<400]; k=np.rint(h/f[1]).astype(int); m=np.rint((h+f0/2)/f[1]).astype(int)
        sc[:,j]=(L[:,k]-L[:,m]).mean(1)
    # smoothest path through the scores
    n2=len(c); D=np.zeros_like(sc); B=np.zeros(sc.shape,int); D[0]=sc[0]; W=12
    for t in range(1,len(fr)):
        best=np.full(n2,-1e9); arg=np.zeros(n2,int)
        for d in range(-W,W+1):
            v=np.full(n2,-1e9); a=max(0,d); b=min(n2,n2+d); v[a-0:b]=D[t-1][a-d:b-d]-0.012*abs(d)
            u=v>best; best[u]=v[u]; arg[u]=np.arange(n2)[u]-d
        D[t]=best+sc[t]; B[t]=arg
    j=D[-1].argmax(); path=[j]
    for t in range(len(fr)-1,0,-1): j=B[t][j]; path.append(j)
    path=np.array(path[::-1]); return (fr+n/2)/r,c[path],sc[np.arange(len(fr)),path],S,f,x,r
# Two-stroke: follows the firing note itself. Anchors (second, Hz) settle the places where it could be heard an octave off.
def track_note(p,lo=62.,hi=270.,r=4000,n=1000,hop=100,W=14,steps=260,top=900,pen=.02,anchors=()):
    x=load(p,r); w=np.hanning(n); fr=np.arange(0,len(x)-n,hop); nf=8*n
    S=np.array([np.abs(np.fft.rfft(x[i:i+n]*w,nf)) for i in fr]); f=np.fft.rfftfreq(nf,1/r)
    L=np.log(S+1e-3*S.max(1,keepdims=True)+1e-9); k=np.ones(301)/301; L-=np.apply_along_axis(lambda v:np.convolve(v,k,'same'),1,L)
    c=np.geomspace(lo,hi,steps); sc=np.zeros((len(fr),steps))
    for j,f0 in enumerate(c):
        h=np.arange(1,25)*f0; h=h[h<top]; a=np.rint(h/f[1]).astype(int); m=np.rint((h+f0/2)/f[1]).astype(int); wt=1/np.sqrt(np.arange(1,len(h)+1))
        own=(L[:,a]*wt).sum(1)/wt.sum(); half=(L[:,m]*wt).sum(1)/wt.sum(); one=L[:,a[0]]
        # Half orders are natural in a twin, but if they are the stronger ones the true note is an octave down.
        sc[:,j]=.6*own+.4*one-.8*np.maximum(0,half-own)
    for at,hz in anchors:
        I=np.abs((fr+n/2)/r-at)<.1; sc[I]-=8*np.minimum(1,np.abs(np.log(c/hz))/.12)
    D=np.zeros_like(sc); B=np.zeros(sc.shape,int); D[0]=sc[0]
    for t in range(1,len(fr)):
        best=np.full(steps,-1e9); arg=np.zeros(steps,int)
        for d in range(-W,W+1):
            v=np.full(steps,-1e9); a=max(0,d); b=min(steps,steps+d); v[a:b]=D[t-1][a-d:b-d]-pen*abs(d); u=v>best; best[u]=v[u]; arg[u]=np.arange(steps)[u]-d
        D[t]=best+sc[t]; B[t]=arg
    j=D[-1].argmax(); P=[j]
    for t in range(len(fr)-1,0,-1): j=B[t][j]; P.append(j)
    P=np.array(P[::-1]); return (fr+n/2)/r,c[P],sc[np.arange(len(fr)),P],S,f,x,r
Here = os.path.dirname(os.path.abspath(__file__))
Rate = 24000
smooth = lambda v, n: np.convolve(np.pad(v, n // 2, "edge"), np.ones(n) / n, "valid")[:len(v)]
z = lambda v: (v - v.mean()) / v.std()


def engine_only(x, t, note, keep):
    """Turns down what lies between the engine's harmonics: belt, snow and wind. note is the spacing of the harmonics in Hz."""
    n, hop = 2048, 512
    w = np.sqrt(np.hanning(n + 1)[:-1]); pad = np.pad(x, n); y = np.zeros(len(pad)); f = np.fft.rfftfreq(n, 1 / Rate)
    before = after = 0.
    for i in range(0, len(pad) - n, hop):
        c = (i - n + n / 2) / Rate
        f0 = np.interp(c, t, note); sweep = abs(np.interp(c + .02, t, note) - np.interp(c - .02, t, note))
        k = np.maximum(1, np.rint(f / f0)); off = np.abs(f - k * f0); width = 13 + k * sweep   # a changing speed smears the upper ones
        m = np.exp(-.5 * (np.maximum(0, off - width * .5) / (width * .5)) ** 2)
        # Far up the harmonics run together, so there everything is turned down alike.
        blur = np.clip((width - .30 * f0) / (.35 * f0), 0, 1); m = m * (1 - blur) + .45 * blur
        g = keep + (1 - keep) * m; g[f < 60] = keep
        S = np.fft.rfft(pad[i:i + n] * w); y[i:i + n] += np.fft.irfft(S * g) * w
    return y[n:n + len(x)] / 2


def make(rec, out, speed, lo, hi, least, need, skip, keep=1.):
    """speed gives (time, rpm, fit); lo..hi is the range with plenty of tape; need is how long a stretch must be clean; skip lists seconds to leave out."""
    src = next(p for p in (os.path.join(Here, "rec", rec + e) for e in (".wav", ".mp3")) if os.path.exists(p))
    t, rpm, fit = speed(src)
    x = load(src, Rate)
    if keep < 1: x = engine_only(x, t, rpm / 60, keep)   # a crank turn is the lowest note of a two-stroke
    frames = int(len(x) / (Rate * .05))
    at = np.arange(frames) * .05
    fit = np.interp(at, t, smooth(fit, 5)); rpm = np.interp(at, t, rpm)
    seg = lambda i, v: v[max(0, int((at[i] - .15) * Rate)):int((at[i] + .15) * Rate)]
    d = np.diff(x, prepend=0)
    rms = np.array([np.sqrt(np.mean(seg(i, x) ** 2)) for i in range(frames)]) + 1e-6; high = np.array([np.sqrt(np.mean(seg(i, d) ** 2)) for i in range(frames)]) + 1e-6
    rest = lambda v: z(np.log(v) - np.polyval(np.polyfit(rpm, np.log(v), 1), rpm))
    rise = z(np.clip(np.gradient(rpm, .05), -250, 250))
    # Working hard: brighter and louder than usual for the speed, or gaining speed. A machine that drives around gets louder just by coming closer, so there only the brightness counts.
    effort = smooth(rest(rms) + .6 * rest(high) + .8 * rise if rec == "bulldozer" else rest(high / rms) + 1.2 * rise, 9)
    load01 = effort.argsort().argsort() / (frames - 1)
    ok = ((fit > least) & (at > .3) & (at < at[-1] - .5)).astype(float)
    for a, b in skip: ok[(at >= a) & (at < b)] = 0
    top = np.abs(x).max()
    gain = .1 / smooth(rms, 9) * top * 32768 / 32000
    pcm = np.clip(x / top * 32000, -32767, 32767).astype("<i2")
    with open(os.path.join(Here, "../../Content/Sounds", out), "wb") as f:
        f.write(struct.pack("<4sIIIIfff", b"SGR2", Rate, len(pcm), frames, int(Rate * .05), lo, hi, need))
        f.write(np.stack([rpm, load01, gain, ok], 1).astype("<f4").tobytes()); f.write(pcm.tobytes())
    print(f"{out}: {len(pcm) / Rate:.0f} s, {rpm.min():.0f}-{rpm.max():.0f} rpm, {ok.mean():.0%} usable")
    for a, b in ((0, .15), (.15, .4), (.4, .7), (.7, 1.01)):
        I = (ok > 0) & (rpm >= lo + a * (hi - lo)) & (rpm < lo + b * (hi - lo)); print(f"   {lo + a * (hi - lo):5.0f} rpm and up: {I.sum() * .05:4.1f} s, effort {np.percentile(load01[I], [10, 90]).round(2) if I.any() else '-'}")


def diesel(src):
    t, f0, fit, *_ = track(src)
    return t, smooth(f0, 5) * 120, fit


def sled(src):
    t, f, fit, *_ = track_note(src, pen=.03, anchors=[(1, 75), (5, 75), (8.8, 75), (18.6, 184), (20.5, 142), (23, 131), (25.4, 115), (27.7, 75), (37.9, 127), (38.6, 131), (42, 77), (47, 77)])
    return t, smooth(f, 3) * 30, fit   # a twin fires twice a turn


make("bulldozer", "Diesel.bin", diesel, 1020, 1500, .65, 1.1, ())
make("snowmobile", "Snowmobile.bin", sled, 2240, 6900, .8, .6, ((0, 1.9), (9.3, 10.4)), .16)   # swans, and a hand on the throttle
