#!/usr/bin/env python3
"""benchmarks_tracking_keeper_cross.py — the keeper and their cross, from tracking (12/02, docs/goals-conceded-vs-principles.md
"Fix 3"): where the defending keeper stands when it is kicked, who reaches it first, and when it is the keeper, how high the
ball is, how far off his line, how far he went for it.

    python3 -I game/scripts/benchmarks_tracking_keeper_cross.py <dfl dir>

Source: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL (7 matches, TRACAB
25 Hz ball with height, players read at 5 Hz). A cross = in play, the ball leaves the ground (last frame under 0.5 m) in the
kicker's attacking third (70 m+ off his own goal) from wide (13.84 m+ off the middle), rises past 3 m, and comes down
(through 2.4 m, or is met) inside their box. First to it = the first 25 Hz frame with a player within 1.5 m of the ball
(players at the 5 Hz frame at or before, so up to 0.2 s stale) while it is under 3.2 m, the kicker excluded for 0.4 s.
Depths are metres off the defending goal line. FH original.
"""
import collections, glob, os, re, sys, math, multiprocessing
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_tracking as bt


def one(pos_path):
    d = os.path.dirname(pos_path); mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    comp, season, home, guest, length, keepers = bt.dfl_info(info)
    half = length / 2; team_of = {home: 0, guest: 1}
    ball = {}; pl = collections.defaultdict(dict); who = {}
    set_re = re.compile(r'GameSection="([^"]+)".*TeamId="([^"]+)".*PersonId="([^"]+)"')
    sec = None; isb = False; skip = True; cur = None
    for line in open(pos_path, encoding="utf8", buffering=1 << 22):
        s = line.lstrip()
        if s.startswith("<Frame "):
            if skip: continue
            a = s.split('"'); n = int(a[1])
            if isb:
                st = re.search(r'BallStatus="(\d)"', s); po = re.search(r'BallPossession="(\d)"', s)
                ball[(sec, n)] = (float(a[5]), float(a[7]), float(a[9]), bool(st and st.group(1) == "1"),
                                  int(po.group(1)) - 1 if po and po.group(1) in "12" else -1)
            elif n % 5 == 0: pl[(sec, n)][cur] = (float(a[5]), float(a[7]))
        elif s.startswith("<FrameSet "):
            sec, tid, pid = set_re.search(s).groups()
            isb = tid.upper() == "BALL"; skip = not isb and tid not in team_of
            if not skip and not isb: cur = pid; who[pid] = team_of[tid]
    out = []
    for sc in sorted({k[0] for k in ball}):
        ks = sorted(k[1] for k in ball if k[0] == sc)
        gx = {0: [], 1: []}
        for n in ks[::250]:
            for pid, p in pl.get((sc, n - n % 5), {}).items():
                if pid in keepers: gx[who[pid]].append(p[0])
        side = {t: (-1 if (sum(v) / len(v) if v else 0) < 0 else 1) for t, v in gx.items()}   # own goal at side*half
        i = 1
        while i < len(ks):
            n = ks[i]; bx, by, bz, live, po = ball[(sc, n)]
            if not (live and po >= 0 and bz < 0.5 and ks[i - 1] == n - 1): i += 1; continue
            # n = a frame on the ground; the launch is the last such frame before it rises
            j = i
            while j + 1 < len(ks) and ks[j + 1] == ks[j] + 1 and ball[(sc, ks[j + 1])][2] < 0.5: j += 1
            if j + 1 >= len(ks): break
            l = ks[j]; lx, ly, _, llive, lpo = ball[(sc, l)]
            dt = 1 - lpo if lpo >= 0 else -1
            if not llive or dt < 0 or half - lx * side[lpo] < 70 or abs(ly) < 13.84: i = j + 1; continue
            # follow the flight up to 3 s
            top = 0.0; first = None; drop = None; m = j + 1
            ps0 = pl.get((sc, l - l % 5), {})
            kick = min(((math.hypot(p[0] - lx, p[1] - ly), pid) for pid, p in ps0.items()), default=(99, None))[1]
            while m < len(ks) and ks[m] == ks[m - 1] + 1 and ks[m] - l <= 75:
                f = ks[m]; fx, fy, fz, flive, _ = ball[(sc, f)]
                if not flive: break
                top = max(top, fz)
                if top > 3.0 and drop is None and ball[(sc, ks[m - 1])][2] > 2.4 >= fz: drop = (fx, fy)
                if top > 3.0 and fz < 3.2:
                    ps = pl.get((sc, f - f % 5), {})
                    near = min(((math.hypot(p[0] - fx, p[1] - fy), pid) for pid, p in ps.items()
                                if not (pid == kick and f - l < 10)), default=(99, None))
                    if near[0] < 1.5: first = (near[1], fx, fy, fz, f); break
                if top > 3.0 and fz < 0.3 and drop is not None and f - l > 10: pass
                m += 1
            i = m + 1
            if top <= 3.0: continue
            at = (first[1], first[2]) if first else drop
            if at is None: continue
            dep = half - at[0] * side[dt]
            if not (0 <= dep <= 16.5 and abs(at[1]) <= 20.16): continue
            gk = next((pid for pid in ps0 if pid in keepers and who[pid] == dt), None)
            if gk is None: continue
            g0 = ps0[gk]; g_dep = half - g0[0] * side[dt]
            if first is None: out.append(("none", dep, g_dep, None, None, None)); continue
            pid, fx, fy, fz, f = first
            kind = "keeper" if pid == gk else "outfield" if who[pid] == dt else "attack"
            moved = None
            if kind == "keeper":
                gp = pl.get((sc, f - f % 5), {}).get(gk)
                if gp: moved = math.hypot(gp[0] - g0[0], gp[1] - g0[1])
            out.append((kind, dep, g_dep, fz, moved, (f - l) / 25))
    return out


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    allr = []
    with multiprocessing.Pool(3) as pool:
        for r in pool.imap_unordered(one, files): allr += r
    def q(v):
        v = sorted(x for x in v if x is not None)
        return f"{v[len(v)//4]:4.1f}/{v[len(v)//2]:4.1f}/{v[3*len(v)//4]:4.1f} (n {len(v)})" if v else "-"
    n = len(allr)
    print(f"{len(files)} DFL matches: {n} crosses into the box ({n/(2*len(files)):.1f} a team-match)")
    for k in ("keeper", "outfield", "attack", "none"):
        v = [r for r in allr if r[0] == k]
        print(f"  first to it {k:8s} {100*len(v)/max(n,1):5.1f}%")
    print(f"  keeper off his line at the kick p25/med/p75: {q([r[2] for r in allr])}")
    kp = [r for r in allr if r[0] == "keeper"]
    print(f"  KEEPER FIRST: ball height p25/med/p75 {q([r[3] for r in kp])} | max {max((r[3] for r in kp), default=0):.1f} m")
    print(f"                off his line {q([r[1] for r in kp])} | went {q([r[4] for r in kp])} m | flight {q([r[5] for r in kp])} s")
    print("  keeper's share by where it is met / comes down (0-3/3-6/6-9/9-12/12-16.5 m): " +
          " ".join(f"{100*sum(r[0]=='keeper' for r in allr if b*3 <= r[1] < (b+1)*3 + (4.5 if b == 4 else 0))/max(1,sum(1 for r in allr if b*3 <= r[1] < (b+1)*3 + (4.5 if b == 4 else 0))):3.0f}%"
                   f"(n {sum(1 for r in allr if b*3 <= r[1] < (b+1)*3 + (4.5 if b == 4 else 0))})" for b in range(5)))
