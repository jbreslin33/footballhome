#!/usr/bin/env python3
"""benchmarks_tracking_markdup.py — two on one man, and the man nobody has (slice 3, "his copy of his job"; game/CONCEPTS.md
"The player's brain" slice 3, docs/game-brains.md §10c).

    python3 -I game/scripts/benchmarks_tracking_markdup.py <dfl dir>

Assignments are not in tracking data, so the proxy both sides can produce: every 5 Hz frame in play, the side without the
ball (BallPossession), keepers out; each attacking outfielder within 35 m of the defending goal line and 15 m+ from the
ball (pressing the ball is not marking): DOUBLED = 2+ defending outfielders within 3 m of him; FREE = none within 5 m. By
his metres off the line 0-18 / 18-35. Shares of attacker-frames. fh-game-match prints the same as MARK OVERLAP.
Source: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL. FH original.
"""
import glob, math, multiprocessing, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_tracking as bt  # noqa: E402


class DupTally(bt.ShapeTally):
    def __init__(self, length):
        super().__init__(length)
        self.half = length / 2
        self.n = [0, 0]; self.dbl = [0, 0]; self.free = [0, 0]

    def period(self, frames):
        side = {}
        for t in (0, 1):
            ks = [p[0] for f in frames for p in f[4][t]]
            side[t] = -1 if sum(ks) > 0 else 1   # +1: t attacks +x (its keeper at -x)
        for bx, by, pos, of, gk in frames:
            att, dfn = pos, 1 - pos
            goal_x = -side[dfn] * self.half     # the defending side's own goal line
            for ax, ay in of[att]:
                off = abs(goal_x - ax)
                if off >= 35 or math.hypot(ax - bx, ay - by) < 15:
                    continue
                z = 0 if off < 18 else 1
                near = [math.hypot(dx - ax, dy - ay) for dx, dy in of[dfn]]
                self.n[z] += 1
                self.dbl[z] += sum(1 for d in near if d <= 3) >= 2
                self.free[z] += not any(d <= 5 for d in near)

    def result(self):
        return {"n": self.n, "dbl": self.dbl, "free": self.free}


def one(pos_path):
    d = os.path.dirname(pos_path)
    mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    bt.ShapeTally = DupTally
    return bt.dfl_match(pos_path, info)[2]


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    n, dbl, free = [0, 0], [0, 0], [0, 0]
    with multiprocessing.Pool(2) as pool:
        for r in pool.imap_unordered(one, files):
            for z in (0, 1):
                n[z] += r["n"][z]; dbl[z] += r["dbl"][z]; free[z] += r["free"][z]
    print(f"MARK OVERLAP — DFL, {len(files)} matches: attackers 15 m+ from the ball, by m off the defending line")
    for z, nm in enumerate(("0-18 m", "18-35 m")):
        print(f"  {nm:7s} doubled (2+ within 3 m) {100 * dbl[z] / max(1, n[z]):.1f}% | free (none within 5 m) "
              f"{100 * free[z] / max(1, n[z]):.1f}% | {n[z] / 5 / 60 / len(files) / 2:.1f} attacker-min a team-match")
