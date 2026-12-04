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
        self.dens = [[0, 0] for _ in range(12)]   # box attacker-frames by defenders within 18 m of the line: [n, doubled]
        self.bwide = [[0, 0] for _ in range(3)]
        self.bx = [[0, 0, 0] for _ in range(3)]
        self.offs = [[0, 0] for _ in range(3)]; lines = []
        self.line = [[[], []] for _ in range(3)]   # by ball band: deepest outfielder m off line, gap to the 3rd deepest   # by ball m off the defending line 0-35 / 35-70 / 70+: [attacker-frames in their half, offside position]   # by ball m off the line 0-18 / 18-35 / 35+: [n, sum defenders in box, n with <=2]    # by ball: |y| < 10 / 10-20 / 20+ m (central v wide, crosses)

    def period(self, frames):
        side = {}
        for t in (0, 1):
            ks = [p[0] for f in frames for p in f[4][t]]
            side[t] = -1 if sum(ks) > 0 else 1   # +1: t attacks +x (its keeper at -x)
        for bx, by, pos, of, gk in frames:
            att, dfn = pos, 1 - pos
            goal_x = -side[dfn] * self.half     # the defending side's own goal line
            # offside position (Law 11): in their half, nearer their line than the ball and than their second-last (keeper in)
            dl = sorted(abs(goal_x - x) for x, _ in of[dfn] + list(gk[dfn]))
            ol = sorted(abs(goal_x - x) for x, _ in of[dfn])
            if len(ol) >= 4:
                bo_ = abs(goal_x - bx); u_ = 0 if bo_ < 35 else 1 if bo_ < 70 else 2
                self.line[u_][0].append(ol[0]); self.line[u_][1].append(ol[2] - ol[0])
            if len(dl) >= 2:
                sl = dl[1]; bo = abs(goal_x - bx); u = 0 if bo < 35 else 1 if bo < 70 else 2
                for ax, ay in of[att]:
                    o = abs(goal_x - ax)
                    if o >= self.half:
                        continue
                    self.offs[u][0] += 1; self.offs[u][1] += o < sl and o < bo
            for ax, ay in of[att]:
                off = abs(goal_x - ax)
                if off >= 35 or math.hypot(ax - bx, ay - by) < 15:
                    continue
                z = 0 if off < 18 else 1
                near = [math.hypot(dx - ax, dy - ay) for dx, dy in of[dfn]]
                self.n[z] += 1
                self.dbl[z] += sum(1 for d in near if d <= 3) >= 2
                self.free[z] += not any(d <= 5 for d in near)
                if z == 0:
                    k = min(11, sum(1 for dx, dy in of[dfn] if abs(goal_x - dx) < 18 and abs(dy) < 25))
                    db = sum(1 for d in near if d <= 3) >= 2
                    self.dens[k][0] += 1; self.dens[k][1] += db
                    w = 0 if abs(by) < 10 else 1 if abs(by) < 20 else 2
                    self.bwide[w][0] += 1; self.bwide[w][1] += db
                    bo = abs(goal_x - bx); u = 0 if bo < 18 else 1 if bo < 35 else 2
                    self.bx[u][0] += 1; self.bx[u][1] += k; self.bx[u][2] += k <= 2

    def result(self):
        return {"n": self.n, "dbl": self.dbl, "free": self.free, "dens": self.dens, "bwide": self.bwide, "bx": self.bx, "offs": self.offs, "line": [[sorted(a)[len(a) // 2] if a else 0, sorted(b)[len(b) // 2] if b else 0, sum(1 for x in b if x > 5) / max(1, len(b))] for a, b in self.line]}


def one(pos_path):
    d = os.path.dirname(pos_path)
    mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    bt.ShapeTally = DupTally
    return bt.dfl_match(pos_path, info)[2]


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    n, dbl, free = [0, 0], [0, 0], [0, 0]
    dens = [[0, 0] for _ in range(12)]; bw = [[0, 0] for _ in range(3)]; bxx = [[0, 0, 0] for _ in range(3)]; offs = [[0, 0] for _ in range(3)]; lines = []
    with multiprocessing.Pool(2) as pool:
        for r in pool.imap_unordered(one, files):
            for z in (0, 1):
                n[z] += r["n"][z]; dbl[z] += r["dbl"][z]; free[z] += r["free"][z]
            for k in range(12):
                dens[k][0] += r["dens"][k][0]; dens[k][1] += r["dens"][k][1]
            for k in range(3):
                bw[k][0] += r["bwide"][k][0]; bw[k][1] += r["bwide"][k][1]
                for j in range(3): bxx[k][j] += r["bx"][k][j]
                offs[k][0] += r["offs"][k][0]; offs[k][1] += r["offs"][k][1]
            lines.append(r["line"])
    print(f"MARK OVERLAP — DFL, {len(files)} matches: attackers 15 m+ from the ball, by m off the defending line")
    for z, nm in enumerate(("0-18 m", "18-35 m")):
        print(f"  {nm:7s} doubled (2+ within 3 m) {100 * dbl[z] / max(1, n[z]):.1f}% | free (none within 5 m) "
              f"{100 * free[z] / max(1, n[z]):.1f}% | {n[z] / 5 / 60 / len(files) / 2:.1f} attacker-min a team-match")
    tot = max(1, sum(d[0] for d in dens))
    print("  box attackers by defending outfielders within 18 m of the line (|y|<25): share of frames, doubled %")
    print("    " + " | ".join(f"{k}{'+' if k == 11 else ''}: {100 * d[0] / tot:.0f}% {100 * d[1] / max(1, d[0]):.0f}" for k, d in enumerate(dens) if d[0]))
    print("  box attackers by the ball's |y|: " + " | ".join(f"{nm} {100 * d[0] / tot:.0f}% of frames, doubled {100 * d[1] / max(1, d[0]):.1f}%" for nm, d in zip(("<10 m", "10-20", "20+"), bw)))
    print("  box attackers by the ball's m off the line: " + " | ".join(f"{nm} {100 * d[0] / tot:.0f}% of frames, defenders in box mean {d[1] / max(1, d[0]):.1f}, <=2 {100 * d[2] / max(1, d[0]):.0f}%" for nm, d in zip(("0-18", "18-35", "35+"), bxx)))
    print("  attackers in their half standing offside, by the ball's m off the line: " + " | ".join(f"{nm} {100 * d[1] / max(1, d[0]):.1f}%" for nm, d in zip(("0-35", "35-70", "70+"), offs)))
    print("  the last man, by the ball's m off the line (median of match medians): deepest outfielder m off line / gap to the 3rd deepest m / gap > 5 m %: " + " | ".join(
        f"{nm} {sorted(l[u][0] for l in lines)[len(lines) // 2]:.1f} / {sorted(l[u][1] for l in lines)[len(lines) // 2]:.1f} / {100 * sorted(l[u][2] for l in lines)[len(lines) // 2]:.0f}%" for u, nm in enumerate(("0-35", "35-70", "70+"))))
