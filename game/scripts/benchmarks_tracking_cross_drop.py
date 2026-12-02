#!/usr/bin/env python3
"""benchmarks_tracking_cross_drop.py — who is in the box when their cross comes down (12/02, docs/goals-conceded-vs-principles.md
"Fix 3": a quarter of sim crosses aimed 6-12 m out reach nobody and run on to the keeper; real, 3.7 %).

    python3 -I game/scripts/benchmarks_tracking_cross_drop.py real <dfl dir>
    python3 -I game/scripts/benchmarks_tracking_cross_drop.py <label> cx1.err [cx2.err ...]   # fh-game-match GAME_CROSS_TRACE=1

Real: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL (7 matches, TRACAB 25 Hz
ball with height, players at 5 Hz, the frame at or before). A cross = in play, the ball leaves the ground (last frame under
0.5 m) in the kicker's attacking third (70 m+ off his own goal) from wide (13.84 m+ off the middle) and rises past 3 m; its
first frame coming down through 2.4 m inside the defending box. Sim: the same moment for a cross the brain ordered (open play).
At that moment, outfielders only: how many of each side in the box, in the 6-yard band (0-6 m off the defending line), 6-12 m
and 12-16.5 m; the nearest of each side to the ball; how many within 3 m. Depths are metres off the defending goal line.
FH original.
"""
import collections, glob, os, re, sys, math, multiprocessing
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def dfl_one(pos_path):
    import benchmarks_tracking as bt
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
            j = i
            while j + 1 < len(ks) and ks[j + 1] == ks[j] + 1 and ball[(sc, ks[j + 1])][2] < 0.5: j += 1
            if j + 1 >= len(ks): break
            l = ks[j]; lx, ly, _, llive, lpo = ball[(sc, l)]
            if not llive or lpo < 0 or half - lx * side[lpo] < 70 or abs(ly) < 13.84: i = j + 1; continue
            dt = 1 - lpo; top = 0.0; m = j + 1; rec = None
            while m < len(ks) and ks[m] == ks[m - 1] + 1 and ks[m] - l <= 100:
                f = ks[m]; fx, fy, fz, flive, _ = ball[(sc, f)]
                if not flive: break
                top = max(top, fz)
                if top > 3.0 and ball[(sc, ks[m - 1])][2] > 2.4 >= fz:
                    dep = half - fx * side[dt]
                    if 0 <= dep <= 16.5 and abs(fy) <= 20.16:
                        ps = pl.get((sc, f - f % 5), {})
                        men = [(0 if who[pid] == lpo else 1, half - p[0] * side[dt], p[1], math.hypot(p[0] - fx, p[1] - fy))
                               for pid, p in ps.items() if pid not in keepers]
                        rec = (dep, men)
                    break
                m += 1
            i = m + 1
            if rec: out.append(rec)
    return out


def sim(paths):
    out = []
    for pth in paths:
        for l in open(pth):
            if not l.startswith("CX "): continue
            f = l.split(); bx, by = float(f[4]), float(f[5]); att = int(f[7]); hx = float(f[9])
            sg = 1 if att == 0 else -1   # att attacks +x when 0: the defending line at sg*hx
            dep = hx - bx * sg; men = []
            for t in f[10:]:
                tm, x, y, why = t.split(","); x, y = float(x), float(y)
                men.append((0 if int(tm) == att else 1, hx - x * sg, y, math.hypot(x - bx, y - by)))
            out.append((dep, men))
    return out


def show(name, R):
    n = len(R)
    def med(v):
        v = sorted(v); return f"{v[len(v)//2]:4.1f}" if v else "  - "
    def avg(f): return sum(f(r) for r in R) / max(n, 1)
    inbox = lambda men, s: [m for m in men if m[0] == s and m[1] <= 16.5 and abs(m[2]) <= 20.16]
    print(f"{name}: {n} crosses coming down in the box (drop m off the line med {med([r[0] for r in R])})")
    for s, nm in ((1, "defenders"), (0, "attackers")):
        b = [inbox(r[1], s) for r in R]
        print(f"  {nm:9s} in the box {avg(lambda r: len(inbox(r[1], s))):4.1f} | 0-6 m {sum(sum(m[1] < 6 for m in x) for x in b)/max(n,1):3.1f}"
              f" | 6-12 m {sum(sum(6 <= m[1] < 12 for m in x) for x in b)/max(n,1):3.1f} | 12-16.5 m {sum(sum(m[1] >= 12 for m in x) for x in b)/max(n,1):3.1f}"
              f" | nearest to the ball med {med([min((m[3] for m in r[1] if m[0] == s), default=99) for r in R])} m"
              f" | within 3 m {avg(lambda r: sum(m[3] < 3 for m in r[1] if m[0] == s)):3.1f}"
              f" | none within 3 m {100*sum(all(m[3] >= 3 for m in r[1] if m[0] == s) for r in R)/max(n,1):4.1f}%")
    print(f"  nobody within 3 m {100*sum(all(m[3] >= 3 for m in r[1]) for r in R)/max(n,1):4.1f}% | by where it comes down (0-6 / 6-12 / 12-16.5 m): "
          + " ".join(f"{100*sum(all(m[3] >= 3 for m in r[1]) for r in R if lo <= r[0] < hi)/max(1,sum(1 for r in R if lo <= r[0] < hi)):4.1f}%"
                     f"(n {sum(1 for r in R if lo <= r[0] < hi)})" for lo, hi in ((0, 6), (6, 12), (12, 16.6))))


if __name__ == "__main__":
    if sys.argv[1] == "real":
        files = sorted(glob.glob(os.path.join(sys.argv[2], "DFL_04_03_positions_raw_observed_*.xml")))
        R = []
        with multiprocessing.Pool(3) as pool:
            for r in pool.imap_unordered(dfl_one, files): R += r
        show(f"real DFL ({len(files)} matches)", R)
    else:
        show(sys.argv[1], sim(sys.argv[2:]))
