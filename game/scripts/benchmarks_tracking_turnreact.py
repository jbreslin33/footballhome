#!/usr/bin/env python3
"""benchmarks_tracking_turnreact.py — after a side loses the ball, how long until each of its outfielders turns for
home (G5.265, game/DESIGN.md §8.371; owner 11/27: "different players will come to conclusions at different times").

    python3 -I game/scripts/benchmarks_tracking_turnreact.py <dfl dir>

Source: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL (7 matches of
2022/23, TRACAB; loader benchmarks_tracking.py). 5 Hz, ball in play, 9+ outfielders a side.

A LOSS = the possession flag changes side between two in-play samples. For each outfielder of the side that lost it
who was NOT already going home (his speed toward his own goal line at the loss <= 0.5 m/s, velocity from the samples
either side), REACTION = the first sample, up to 5 s, where he moves toward his own goal line at 2 m/s+, while the
other side still has the ball (a loss won back first is dropped for him). By his distance from the ball at the loss.
Reported: median / p25 / p75 s, share turned within 1 / 2 s, share not turned in 5 s. fh-game-match prints the same as
TURN REACTION. FH original.
"""
import collections, glob, math, multiprocessing, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_tracking as bt   # noqa: E402

BINS = ((0, 10, "0-10 m"), (10, 20, "10-20 m"), (20, 35, "20-35 m"), (35, 999, "35+ m"))
MAXF = 25   # 5 s at 5 Hz


def bin_of(d):
    for i, (lo, hi, _) in enumerate(BINS):
        if lo <= d < hi:
            return i
    return len(BINS) - 1


class ReactTally(bt.ShapeTally):
    def __init__(self, length):
        super().__init__(length)
        self.t = [[] for _ in BINS]      # reaction seconds
        self.none = [0] * len(BINS)      # not turned in 5 s
        self.skip = [0] * len(BINS)      # already going home at the loss
        self.losses = 0

    def period(self, frames):
        side = {}
        for t in (0, 1):
            ks = [p[0] for f in frames for p in f[4][t]] or [p[0] for f in frames for p in f[3][t]]
            side[t] = -1 if sum(ks) > 0 else 1   # +1: t attacks +x, so its own goal is at -x
        for i in range(2, len(frames) - 1):
            a, prev = frames[i], frames[i - 1]
            if a[2] == prev[2]:
                continue
            lo = 1 - a[2]
            if len(a[3][lo]) < 9 or len(prev[3][lo]) != len(a[3][lo]):
                continue
            self.losses += 1
            home = -side[lo]   # +1: his own goal is toward +x
            n = len(a[3][lo])
            for k in range(n):
                def vhome(j):
                    f0, f1 = frames[j - 1][3][lo], frames[j + 1][3][lo]
                    if len(f0) != n or len(f1) != n:
                        return None
                    return home * (f1[k][0] - f0[k][0]) / (2 * bt.DT)
                v0 = vhome(i)
                if v0 is None:
                    continue
                px, py = a[3][lo][k]
                b = bin_of(math.hypot(px - a[0], py - a[1]))
                if v0 > 0.5:
                    self.skip[b] += 1
                    continue
                got, lost_back = None, False
                for j in range(1, MAXF + 1):
                    q = i + j
                    if q + 1 >= len(frames) or frames[q][2] != a[2]:
                        lost_back = True
                        break
                    v = vhome(q)
                    if v is None:
                        lost_back = True
                        break
                    if v >= 2.0:
                        got = j * bt.DT
                        break
                if got is not None:
                    self.t[b].append(got)
                elif not lost_back:
                    self.none[b] += 1

    def result(self):
        return {"t": self.t, "none": self.none, "skip": self.skip, "losses": self.losses}


def one(pos_path):
    d = os.path.dirname(pos_path)
    mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    bt.ShapeTally = ReactTally
    _, _, res = bt.dfl_match(pos_path, info)
    return res


def q(v, p):
    if not v:
        return float("nan")
    v = sorted(v)
    return v[min(len(v) - 1, int(p * len(v)))]


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    T = [[] for _ in BINS]
    none = [0] * len(BINS)
    skip = [0] * len(BINS)
    losses = 0
    with multiprocessing.Pool(2) as pool:
        for r in pool.imap_unordered(one, files):
            for b in range(len(BINS)):
                T[b] += r["t"][b]
                none[b] += r["none"][b]
                skip[b] += r["skip"][b]
            losses += r["losses"]
    print(f"TURN REACTION — DFL, {len(files)} matches, {losses / (2 * len(files)):.1f} losses a team-match: the losing side's "
          "outfielders not already going home (<= 0.5 m/s toward their goal); first 2 m/s+ toward their own goal line, up to 5 s")
    for b, (_, _, name) in enumerate(BINS):
        n = len(T[b]) + none[b]
        if not n:
            continue
        w1 = sum(1 for x in T[b] if x <= 1.0) / n
        w2 = sum(1 for x in T[b] if x <= 2.0) / n
        print(f"  {name:8s} median {q(T[b], 0.5):.1f} s (p25 {q(T[b], 0.25):.1f}, p75 {q(T[b], 0.75):.1f}) | "
              f"within 1 s {100 * w1:.0f}%, 2 s {100 * w2:.0f}%, not in 5 s {100 * none[b] / n:.0f}% | n {n}, already going {skip[b]}")
