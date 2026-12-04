#!/usr/bin/env python3
"""benchmarks_tracking_turnreact_roles.py — after a loss, who runs home and who stays up, by role and by where he stood
against the ball (brain slice 3's first decision; game-brains.md §10c, game/CONCEPTS.md "The player's brain").

    python3 -I game/scripts/benchmarks_tracking_turnreact_roles.py <dfl dir>

The TURN REACTION cut of benchmarks_tracking_turnreact.py (a loss = the possession flag changes side; each outfielder of
the losing side not already going home, <= 0.5 m/s toward his own goal line; reaction = first 5 Hz sample, up to 5 s, at
2 m/s+ toward his own goal line while the other side keeps it), per man (benchmarks_tracking_turnreact_players.py's
parser), with his role from DFL PlayingPosition (IV* CB, LV/RV FB, D* DM/CM, ZO AM, OLM/ORM wide, ST* ST, HL/HR
wing-backs) and AHEAD of the ball (the ball between him and his own goal) or goal-side of it. Reported: not turned in 5 s
and turned within 1 s, %; then the same by m ahead / behind. fh-game-match prints the role table as "by role" under
TURN REACTION.

12/04 (7 matches): ahead of the ball, strikers do not run home in 5 s 43 % of the time, attacking mids 32, wide men 20,
CB / FB / DM 14-15 (and those turn within 1 s 23-25 %) — the forwards stay up as the outlet.
Source: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL. FH original.
"""
import glob, math, multiprocessing, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_tracking as bt                    # noqa: E402
import benchmarks_tracking_turnreact_players as tp  # noqa: E402

AB = ((-999, -10, "ahead 10+ m"), (-10, 0, "ahead 0-10 m"), (0, 10, "goal-side 0-10 m"), (10, 999, "goal-side 10+ m"))
ROLES = ("CB", "FB", "DM/CM", "AM", "WIDE", "ST", "WB")


def abin(x):
    for i, (lo, hi, _) in enumerate(AB):
        if lo <= x < hi:
            return i
    return len(AB) - 1


def role_of(p):
    if p.startswith("IV"):
        return "CB"
    if p in ("LV", "RV"):
        return "FB"
    if p.startswith("D") or p in ("ZD", "ZM"):
        return "DM/CM"
    if p == "ZO":
        return "AM"
    if p in ("OLM", "ORM", "LA", "RA", "LM", "RM"):
        return "WIDE"
    if p.startswith("ST") or p == "HST":
        return "ST"
    if p in ("HL", "HR"):
        return "WB"
    return p


def one(pos_path):
    d = os.path.dirname(pos_path)
    mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    periods, who = tp.frames_with_ids(pos_path, info)
    pos = dict(re.findall(r'<Player PersonId="([^"]+)"[^>]*PlayingPosition="([A-Z]+)"', open(info, encoding="utf8").read()))
    ev = []   # (role, ahead/behind bin, reaction s or None)
    for fr, gk in periods:
        side = {}
        for t in (0, 1):
            xs = [p[0] for q, p in gk if who.get(q) == t] or [p[0] for _, _, ps in fr for q, p in ps.items() if who[q] == t]
            side[t] = -1 if sum(xs) > 0 else 1
        for i in range(2, len(fr) - 1):
            (k0, b0, p0), (_, bp, _) = fr[i], fr[i - 1]
            if b0[2] == bp[2] or k0[1] - fr[i - 1][0][1] != 5:
                continue
            lo = 1 - b0[2]
            men = [q for q in p0 if who[q] == lo]
            if len(men) < 9:
                continue
            home = -side[lo]

            def vhome(j, q):
                if j + 1 >= len(fr) or fr[j + 1][0][1] - fr[j - 1][0][1] != 10:
                    return None
                a, c = fr[j - 1][2].get(q), fr[j + 1][2].get(q)
                if a is None or c is None:
                    return None
                return home * (c[0] - a[0]) / (2 * bt.DT)

            for q in men:
                v0 = vhome(i, q)
                if v0 is None or v0 > 0.5:
                    continue
                px, _ = p0[q]
                got, lost_back = None, False
                for j in range(1, 26):
                    if i + j + 1 >= len(fr) or fr[i + j][1][2] != b0[2]:
                        lost_back = True
                        break
                    v = vhome(i + j, q)
                    if v is None:
                        lost_back = True
                        break
                    if v >= 2.0:
                        got = j * bt.DT
                        break
                if got is not None or not lost_back:
                    ev.append((role_of(pos.get(q, "")), abin(home * (px - b0[0])), got))
    return ev


def line(X):
    n = max(1, len(X))
    return (f"not in 5 s {100 * sum(1 for x in X if x is None) / n:3.0f}%, within 1 s "
            f"{100 * sum(1 for x in X if x is not None and x <= 1) / n:3.0f}%, n {len(X):4d}")


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    ev = []
    with multiprocessing.Pool(2) as pool:
        for r in pool.imap_unordered(one, files):
            ev += r
    print(f"TURN REACTION BY ROLE — DFL, {len(files)} matches, {len(ev)} reactions (ahead = the ball between him and his goal)")
    for r in ROLES:
        A = [x for g, a, x in ev if g == r and a <= 1]
        B = [x for g, a, x in ev if g == r and a >= 2]
        print(f"  {r:6s} ahead: {line(A)} | goal-side: {line(B)}")
    print("  by where he stood:")
    for a, (_, _, nm) in enumerate(AB):
        print(f"    {nm:16s} {line([x for _, aa, x in ev if aa == a])}")
