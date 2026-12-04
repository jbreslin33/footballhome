#!/usr/bin/env python3
"""benchmarks_tracking_lineflat.py — the back line as ONE line (concept line-hold; slice 3, docs/game-brains.md §10c).

    python3 -I game/scripts/benchmarks_tracking_lineflat.py <dfl dir>

Every 5 Hz frame in play, the side without the ball (BallPossession), 3+ back-line men on (CB = IV*, FB = LV/RV by DFL
PlayingPosition): each man's metres off his own goal line minus his back line's mean (+ = higher than the line), median /
p25 / p75 by the ball's m off that line (0-18 / 18-35 / 35-52 / 52-70 / 70+), for CB, ball-side FB and far FB (by the
ball's y). Also the line's own spread (its highest man minus its deepest) median, and the line's mean m off the line.
The engine's per-role spot tables (DefendingBlock kRealSpotDm) are each role's median on its own; this is how far each
role stands from the line IN THE SAME FRAME. fh-game-match prints the same as THE LINE.
Source: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL. FH original.
"""
import collections, glob, multiprocessing, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_tracking_turnreact_players as tp  # noqa: E402

BANDS = (18, 35, 52, 70, 999)
NB = len(BANDS)


def band(o):
    for i, hi in enumerate(BANDS):
        if o < hi:
            return i
    return NB - 1


def one(pos_path):
    d = os.path.dirname(pos_path)
    mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    periods, who = tp.frames_with_ids(pos_path, info)
    pos = dict(re.findall(r'<Player PersonId="([^"]+)"[^>]*PlayingPosition="([A-Z]+)"', open(info, encoding="utf8").read()))
    out = {k: [[] for _ in range(NB)] for k in ("cb", "fb_ball", "fb_far", "spread", "mean")}
    for fr, gk in periods:
        side = {}
        for t in (0, 1):
            xs = [p[0] for q, p in gk if who.get(q) == t] or [p[0] for _, _, ps in fr for q, p in ps.items() if who[q] == t]
            side[t] = -1 if sum(xs) > 0 else 1
        half = max(abs(p[0]) for _, _, ps in fr[:50] for p in ps.values()) if fr else 52.5
        half = max(half, 52.5)
        for _, b, ps in fr:
            dfn = 1 - b[2]
            gx = -side[dfn] * 52.5
            line = []
            for q, (x, y) in ps.items():
                if who[q] != dfn:
                    continue
                p = pos.get(q, "")
                r = "cb" if p.startswith("IV") else "fb" if p in ("LV", "RV") else None
                if r:
                    line.append((r, abs(gx - x), y))
            if len(line) < 3:
                continue
            m = sum(o for _, o, _ in line) / len(line)
            u = band(abs(gx - b[0]))
            out["mean"][u].append(m)
            out["spread"][u].append(max(o for _, o, _ in line) - min(o for _, o, _ in line))
            for r, o, y in line:
                k = "cb" if r == "cb" else ("fb_ball" if (y >= 0) == (b[1] >= 0) else "fb_far")
                out[k][u].append(round(o - m, 2))
    return out


def q(v, f):
    v = sorted(v)
    return v[int(f * (len(v) - 1))] if v else float("nan")


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    agg = {k: [[] for _ in range(NB)] for k in ("cb", "fb_ball", "fb_far", "spread", "mean")}
    with multiprocessing.Pool(2) as pool:
        for r in pool.imap_unordered(one, files):
            for k in agg:
                for u in range(NB):
                    agg[k][u] += r[k][u]
    print(f"THE LINE — DFL, {len(files)} matches: back-line men (CB/FB) m above their line's mean, med [p25, p75], by the ball's m off the line")
    names = ("0-18", "18-35", "35-52", "52-70", "70+")
    for k in ("cb", "fb_ball", "fb_far"):
        print(f"  {k:8s} " + " | ".join(f"{nm} {q(agg[k][u], .5):+.1f} [{q(agg[k][u], .25):+.1f}, {q(agg[k][u], .75):+.1f}]" for u, nm in enumerate(names)))
    print("  spread (highest − deepest) med [p75]: " + " | ".join(f"{nm} {q(agg['spread'][u], .5):.1f} [{q(agg['spread'][u], .75):.1f}]" for u, nm in enumerate(names)))
    print("  line mean m off its goal line med: " + " | ".join(f"{nm} {q(agg['mean'][u], .5):.1f}" for u, nm in enumerate(names)))
    print("  frames: " + " | ".join(f"{nm} {len(agg['spread'][u])}" for u, nm in enumerate(names)))
