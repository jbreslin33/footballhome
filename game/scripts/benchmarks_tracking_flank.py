#!/usr/bin/env python3
"""benchmarks_tracking_flank.py — who is there when our man has the ball wide near their box (12/02,
docs/goals-conceded-vs-principles.md "Fix 3": from 18-35 m wide real sides play it on down the wing 34 % of the time and back
12 %, ours 19 % and 21 %; real sides reach the 0-18 m wide zone twice as often, and cross from there).

    python3 -I game/scripts/benchmarks_tracking_flank.py real <dfl dir>
    python3 -I game/scripts/benchmarks_tracking_flank.py <label> fl1.err [fl2.err ...]   # fh-game-match GAME_FLANK_TRACE=1

Real: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL (7 matches, TRACAB; the
ball at 25 Hz, players at 5 Hz). A sample = a 5 Hz frame in play where the possession side's nearest outfielder is within
1.5 m of the ball, the ball under 1 m up and slower than 8 m/s (on his feet, not a pass going by), 13.84 m+ off the middle
and 18-35 m off the line it attacks. Sim: the same frames from the trace (an outfielder owns the ball there, every 6th tick).
"Outward" is toward the ball's touchline; depths are metres off the line attacked. Roles in DFL are the starting line-up's
PlayingPosition (a sub's is unknown). FH original.

Per sample, outfielders, the man on the ball left out:
  outside       a mate wider than the ball (1.5 m+ further out) within 15 m along the pitch — the overlap.
  down the line a mate 13.84 m+ wide on the ball's side and 3 m+ nearer their line, within 25 m — the pass on down the wing.
  open          ... with no opponent within 3 m of him.
  near          mates within 10 / 20 m; mates in their box.
  blocked       opponents on the ball's side 9.16 m+ wide and nearer their line than the ball (between it and the byline).
  full-back     the ball-side full-back: metres he is ahead (+) of / behind (-) the ball; the share of samples he is the man on it.
"""
import collections, glob, os, re, sys, math, multiprocessing
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ROLES = ["CB", "FB", "DM", "AM", "Wide", "ST"]   # game/src/ai/Players.hpp Role
DFL_ROLE = {"IVL": 0, "IVR": 0, "IVZ": 0, "LV": 1, "RV": 1, "DML": 2, "DMR": 2, "DLM": 2, "DRM": 2, "DMZ": 2, "ZD": 2,
            "LM": 4, "RM": 4, "OLM": 4, "ORM": 4, "LA": 4, "RA": 4, "ZO": 3, "HST": 5, "STL": 5, "STR": 5, "STZ": 5, "MS": 5}


def dfl_one(pos_path):
    import benchmarks_tracking as bt
    d = os.path.dirname(pos_path); mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    comp, season, home, guest, length, keepers = bt.dfl_info(info)
    pos = dict(re.findall(r'<Player PersonId="([^"]+)"[^>]*PlayingPosition="([^"]+)"', open(info, encoding="utf8").read()))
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
    out = []; spells = []; moves = []
    for sc in sorted({k[0] for k in pl}):
        ks = sorted(k[1] for k in pl if k[0] == sc)
        gx = {0: [], 1: []}
        for n in ks[::50]:
            for pid, p in pl[(sc, n)].items():
                if pid in keepers: gx[who[pid]].append(p[0])
        side = {t: (-1 if (sum(v) / len(v) if v else 0) < 0 else 1) for t, v in gx.items()}   # own goal at side*half
        tl = []
        for n in ks:
            b = ball.get((sc, n)); b1 = ball.get((sc, n + 1))
            if not b or not b1 or not b[3] or b[4] < 0 or b[2] >= 1.0: continue
            if math.hypot(b1[0] - b[0], b1[1] - b[1]) * 25 >= 8: continue
            t = b[4]; bx, by = b[0], b[1]
            dep = half + bx * side[t]   # their line at -side[t]*half
            ps = pl[(sc, n)]
            mine = [(math.hypot(p[0] - bx, p[1] - by), pid) for pid, p in ps.items() if who[pid] == t]
            if not mine: continue
            dc, car = min(mine)
            if dc > 1.5: continue
            tl.append((n / 25, t, car, dep, abs(by)))
            if car in keepers or abs(by) < 13.84 or not (18 <= dep <= 35): continue
            sy = 1 if by > 0 else -1
            men = [(0 if who[pid] == t else 1, half + p[0] * side[t], p[1] * sy, DFL_ROLE.get(pos.get(pid, ""), -1), pid == car)
                   for pid, p in ps.items() if pid not in keepers]
            out.append((dep, abs(by), men))
        spells += spells_of(tl); moves.extend(moves_of(tl))
    return out, spells, moves


def zone(d, a):
    w = a >= 13.84
    return ("W" if w else "C") + ("0" if d < 18 else "18" if d <= 35 else "35" if d <= 52 else "52")


ZONES = ["W52", "C52", "W35", "C35", "W18", "C18", "W0", "C0"]


def moves_of(tl):
    """Every spell anywhere (a man on it, gaps up to 1 s): (his zone, the next man on it's zone / kept / lost / none)."""
    out = []; i = 0
    while i < len(tl):
        j = i
        while j + 1 < len(tl) and tl[j + 1][2] == tl[i][2] and tl[j + 1][0] - tl[j][0] <= 1.01: j += 1
        z0 = zone(tl[i][3], tl[i][4])
        nx = tl[j + 1] if j + 1 < len(tl) and tl[j + 1][0] - tl[j][0] <= 5 else None
        out.append((z0, "none" if nx is None else "lost" if nx[1] != tl[i][1] else "kept" if nx[2] == tl[i][2] else zone(nx[3], nx[4])))
        i = j + 1
    return out


def spells_of(tl):
    """tl: the man on the ball at each 5 Hz sample, (seconds, side, who, metres off the line his side attacks, off the middle).
    A spell starts when a man first has it wide 18-35 m off their line and runs while he keeps it (gaps up to 1 s: a dribble pushed past 1.5 m). Then
    where it went: the next man on it within 5 s."""
    out = []; i = 0
    while i < len(tl):
        t0, sd, w, dep, ay = tl[i]
        if not (ay >= 13.84 and 18 <= dep <= 35) or (i > 0 and tl[i - 1][2] == w and t0 - tl[i - 1][0] <= 1.01):
            i += 1; continue
        j = i
        while j + 1 < len(tl) and tl[j + 1][2] == w and tl[j + 1][0] - tl[j][0] <= 1.01: j += 1
        t1, _, _, dep1, ay1 = tl[j]
        pv = tl[i - 1] if i > 0 and t0 - tl[i - 1][0] <= 5 else None
        if pv is None: came = "none"
        elif pv[1] != sd: came = "regain"
        else:
            d, a = pv[3], pv[4]
            came = ("box" if d < 18 else "wide" if d <= 35 else "wide 35-52" if d <= 52 else "wide own half") if a >= 13.84 else \
                   ("box" if d < 18 else "inside" if d <= 35 else "central 35-52" if d <= 52 else "central own half")
            if pv[2] == w: came = "kept"
        nx = tl[j + 1] if j + 1 < len(tl) and tl[j + 1][0] - t1 <= 5 else None
        if nx is None: kind = "none"
        elif nx[1] != sd: kind = "lost"
        elif nx[2] == w: kind = "kept"
        else:
            d, a = nx[3], nx[4]
            kind = ("byline" if a >= 13.84 else "box") if d < 18 else ("wide" if a >= 13.84 else "inside") if d <= 35 else "back"
        out.append((t1 - t0 + 0.2, dep - dep1, ay1 - ay, kind, came))
        i = j + 1
    return out


def sim(paths):
    out = []; spells = []; moves = []
    for pth in paths:
        tl = []; mcur = None
        for l in open(pth):
            if l.startswith("FO "):
                f = l.split()
                if f[1] != mcur: spells += spells_of(tl); moves.extend(moves_of(tl)); tl = []; mcur = f[1]
                t = int(f[3]); bx, by, hx = float(f[5]), float(f[6]), float(f[7])
                tl.append((int(f[2][1:]) / 30, t, int(f[4]), hx - bx * (1 if t == 0 else -1), abs(by)))
                continue
            if not l.startswith("FL "): continue
            f = l.split(); bx, by = float(f[4]), float(f[5]); att = int(f[7]); hx = float(f[9]); own = int(f[11])
            sg = 1 if att == 0 else -1; sy = 1 if by > 0 else -1
            men = []
            for tok in f[12:]:
                tm, x, y, ro, why, sl = tok.split(","); x, y = float(x), float(y)
                men.append((0 if int(tm) == att else 1, hx - x * sg, y * sy, int(ro), int(sl) == own))
            out.append((hx - bx * sg, abs(by), men))
        spells += spells_of(tl); moves.extend(moves_of(tl))
    return out, spells, moves


def show(name, R, SP, team_matches):
    n = max(len(R), 1)
    def med(v):
        v = sorted(v); return f"{v[len(v)//2]:5.1f}" if v else "    -"
    def pc(k): return f"{100 * k / n:4.1f}%"
    outside = dline = dline_open = out_open = 0; near10 = near20 = inbox = blocked = 0
    fb_ahead = []; fb_car = 0; car_role = collections.Counter(); nearest_opp = []
    for dep, bay, men in R:
        car = next(m for m in men if m[4])
        mates = [m for m in men if m[0] == 0 and not m[4]]; opp = [m for m in men if m[0] == 1]
        def free(m): return all(math.hypot(o[1] - m[1], o[2] - m[2]) >= 3 for o in opp)
        o = [m for m in mates if m[2] >= bay + 1.5 and abs(m[1] - dep) <= 15]
        dl = [m for m in mates if m[2] >= 13.84 and m[1] <= dep - 3 and math.hypot(m[1] - dep, m[2] - bay) <= 25]
        outside += bool(o); out_open += any(free(m) for m in o)
        dline += bool(dl); dline_open += any(free(m) for m in dl)
        near10 += sum(math.hypot(m[1] - dep, m[2] - bay) <= 10 for m in mates)
        near20 += sum(math.hypot(m[1] - dep, m[2] - bay) <= 20 for m in mates)
        inbox += sum(m[1] <= 16.5 and abs(m[2]) <= 20.16 for m in mates)
        blocked += sum(m[2] >= 9.16 and m[1] < dep for m in opp)
        nearest_opp.append(min((math.hypot(m[1] - dep, m[2] - bay) for m in opp), default=99))
        car_role[ROLES[car[3]] if car[3] >= 0 else "?"] += 1
        fbs = [m for m in men if m[0] == 0 and m[3] == 1 and m[2] > 0]
        if fbs:
            fb = max(fbs, key=lambda m: m[2])
            if fb[4]: fb_car += 1
            else: fb_ahead.append(dep - fb[1])
    print(f"{name}: {len(R)} samples of our man on the ball wide 18-35 m off their line (depth med {med([r[0] for r in R])}, off the middle med {med([r[1] for r in R])})")
    print(f"  a mate outside him (overlap) {pc(outside)} (free {pc(out_open)}) | a mate down the line {pc(dline)} (free {pc(dline_open)})")
    print(f"  mates within 10 m {near10/n:3.1f} | within 20 m {near20/n:3.1f} | in their box {inbox/n:3.1f} | nearest opponent med {med(nearest_opp)} m"
          f" | opponents between him and the byline {blocked/n:3.1f}")
    print(f"  ball-side full-back ahead of the ball med {med(fb_ahead)} m (p25/p75 {med(sorted(fb_ahead)[:len(fb_ahead)//2])}/{med(sorted(fb_ahead)[len(fb_ahead)//2:])})"
          f" | he is the man on it {pc(fb_car)}")
    print("  man on it by role: " + " ".join(f"{k} {100*v/n:3.0f}%" for k, v in car_role.most_common()))
    m = max(len(SP), 1); kinds = collections.Counter(s[3] for s in SP)
    print(f"  SPELLS {len(SP)/team_matches:4.1f} a team-match: kept it med {med([s[0] for s in SP])} s | carried toward the byline med {med([s[1] for s in SP])} m"
          f" (p75 {med(sorted(s[1] for s in SP)[len(SP)//2:])}) | outward med {med([s[2] for s in SP])} m | went 5 m+ toward the byline {100*sum(s[1] >= 5 for s in SP)/m:4.1f}%")
    cm = collections.Counter(s[4] for s in SP)
    print("    came from (a team-match): " + " | ".join(f"{k} {cm[k]/team_matches:4.1f}" for k in ("wide own half", "wide 35-52", "central own half", "central 35-52", "inside", "wide", "box", "kept", "regain", "none")))
    print("    next man on it: " + " | ".join(f"{k} {100*kinds[k]/m:4.1f}%" for k in ("byline", "box", "wide", "inside", "back", "kept", "lost", "none")))


def moves_show(MV, tm):
    """Zone to zone, spells a team-match: W/C = wide (13.84 m+ off the middle) / central; 52/35/18/0 = metres off their line."""
    c = collections.Counter(MV); rows = collections.Counter(m[0] for m in MV)
    cols = ZONES + ["kept", "lost", "none"]
    print("  MOVES (spells a team-match, then the next man on it, % of the row): " + " ".join(f"{z:>5s}" for z in cols))
    for z in ZONES:
        print(f"    {z:4s} {rows[z]/tm:5.1f}  " + " ".join(f"{100*c[(z, k)]/max(rows[z],1):5.1f}" for k in cols))


if __name__ == "__main__":
    if sys.argv[1] == "real":
        files = sorted(glob.glob(os.path.join(sys.argv[2], "DFL_04_03_positions_raw_observed_*.xml")))
        R = []; SP = []; MV = []
        with multiprocessing.Pool(3) as pool:
            for r, sp, mv in pool.imap_unordered(dfl_one, files): R += r; SP += sp; MV += mv
        show(f"real DFL ({len(files)} matches)", R, SP, 2 * len(files)); moves_show(MV, 2 * len(files))
    else:
        R, SP, MV = sim(sys.argv[2:])
        nm = sum(len({l.split()[1] for l in open(p) if l.startswith("FO ")}) for p in sys.argv[2:])
        show(sys.argv[1], R, SP, 2 * max(nm, 1)); moves_show(MV, 2 * max(nm, 1))
