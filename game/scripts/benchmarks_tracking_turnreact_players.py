#!/usr/bin/env python3
"""benchmarks_tracking_turnreact_players.py — is the fast turn a MAN or a MOMENT? (brain slice 2, the fast tail;
game-brains.md §10c, game/CONCEPTS.md "The player's brain" slice 2).

    python3 -I game/scripts/benchmarks_tracking_turnreact_players.py <dfl dir>

The same TURN REACTION as benchmarks_tracking_turnreact.py (a loss = the possession flag changes side; each outfielder of
the losing side not already going home, <= 0.5 m/s toward his own goal line; reaction = first 5 Hz sample, up to 5 s,
at 2 m/s+ toward his own goal line while the other side keeps it), but kept PER MAN (DFL PersonId).

Then the question for the engine: real men's 8-20 % fast tail (turned within 1 s) — is it the same few men every time
(a per-player perception profile: some men simply read it sooner) or anyone on any loss (a per-moment draw)?
  * each man's share within 1 s and median, men with 20+ reactions;
  * the spread of those shares against the spread a pure per-moment draw gives (labels shuffled within each distance
    bin, 200 shuffles, fixed seed): spread ratio ~1 = moments, well above 1 = men;
  * the split-half check: each man's odd-numbered losses v his even-numbered ones (correlation of share within 1 s and
    of median reaction across men) — a trait shows up in both halves.
Source: Bassek, Rein, Weber & Memmert (2025), doi 10.6084/m9.figshare.28196177, CC BY, data owner DFL (7 matches of
2022/23, TRACAB). Parsing as benchmarks_tracking.dfl_match, kept with ids. FH original.
"""
import collections, glob, math, multiprocessing, os, random, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_tracking as bt   # noqa: E402

BINS = ((0, 10), (10, 20), (20, 35), (35, 999))
MAXF = 25   # 5 s at 5 Hz
MIN_N = 20


def bin_of(d):
    for i, (lo, hi) in enumerate(BINS):
        if lo <= d < hi:
            return i
    return len(BINS) - 1


def frames_with_ids(pos_path, info_path):
    _, _, home, guest, _, keepers = bt.dfl_info(info_path)
    team_of = {home: 0, guest: 1}
    frames = collections.defaultdict(dict)
    gks = collections.defaultdict(dict)
    ball, who = {}, {}
    cur, section, is_ball, skip = None, None, False, True
    set_re = re.compile(r'GameSection="([^"]+)".*TeamId="([^"]+)".*PersonId="([^"]+)"')
    with open(pos_path, encoding="utf8", buffering=1 << 22) as f:
        for line in f:
            s = line.lstrip()
            if s.startswith("<Frame "):
                if skip:
                    continue
                a = s.split('"')
                n = int(a[1])
                if n % 5:
                    continue
                if is_ball:
                    st = re.search(r'BallStatus="(\d)"', s)
                    po = re.search(r'BallPossession="(\d)"', s)
                    if st and st.group(1) == "1" and po and po.group(1) in "12":
                        ball[(section, n)] = (float(a[5]), float(a[7]), int(po.group(1)) - 1)
                elif cur in keepers:
                    gks[(section, n)][cur] = (float(a[5]), float(a[7]))
                else:
                    frames[(section, n)][cur] = (float(a[5]), float(a[7]))
            elif s.startswith("<FrameSet "):
                section, tid, pid = set_re.search(s).groups()
                is_ball = tid.upper() == "BALL" or "BALL" in pid.upper()
                skip = not is_ball and tid not in team_of
                if not skip and not is_ball:
                    cur = pid
                    who[pid] = team_of[tid]
    out = []
    for sec in sorted({k[0] for k in ball}):
        out.append(([(k, ball[k], frames[k]) for k in sorted(k for k in ball if k[0] == sec)],
                    [p for k in ball if k[0] == sec for p in gks[k].items()]))
    return out, who


def one(pos_path):
    d = os.path.dirname(pos_path)
    mid = pos_path.rsplit("_", 1)[1]
    info = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    periods, who = frames_with_ids(pos_path, info)
    ev = []   # (person, bin, reaction s or None = not in 5 s)
    for fr, gk in periods:
        side = {}
        for t in (0, 1):
            xs = [p[0] for q, p in gk if who.get(q) == t] or [p[0] for _, _, ps in fr for q, p in ps.items() if who[q] == t]
            side[t] = -1 if sum(xs) > 0 else 1   # +1: t attacks +x (its keeper stands at -x), as turnreact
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
                px, py = p0[q]
                b = bin_of(math.hypot(px - b0[0], py - b0[1]))
                got, lost_back = None, False
                for j in range(1, MAXF + 1):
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
                    ev.append((q, b, got))
    return ev


def med(v):
    v = sorted(x if x is not None else 9.0 for x in v)
    return v[len(v) // 2] if v else float("nan")


def corr(a, b):
    n = len(a)
    ma, mb = sum(a) / n, sum(b) / n
    sa = math.sqrt(sum((x - ma) ** 2 for x in a))
    sb = math.sqrt(sum((x - mb) ** 2 for x in b))
    return sum((x - ma) * (y - mb) for x, y in zip(a, b)) / (sa * sb) if sa and sb else float("nan")


def fast(x):
    return 1.0 if x is not None and x <= 1.0 else 0.0


def resid_shares(ev, base):
    """Each man's share within 1 s minus what his distance mix predicts (the bin base rates)."""
    by = collections.defaultdict(list)
    for q, b, x in ev:
        by[q].append(fast(x) - base[b])
    return {q: sum(v) / len(v) for q, v in by.items() if len(v) >= MIN_N}


def sd(v):
    m = sum(v) / len(v)
    return math.sqrt(sum((x - m) ** 2 for x in v) / len(v))


if __name__ == "__main__":
    files = sorted(glob.glob(os.path.join(sys.argv[1], "DFL_04_03_positions_raw_observed_*.xml")))
    ev = []
    with multiprocessing.Pool(2) as pool:
        for i, r in enumerate(pool.imap_unordered(one, files)):
            ev += [(f"{i}:{q}", b, x) for q, b, x in r]   # (ids are per match; a man in two matches counts twice)
    base = []
    for b in range(len(BINS)):
        xs = [fast(x) for _, bb, x in ev if bb == b]
        base.append(sum(xs) / len(xs) if xs else 0.0)
    real = resid_shares(ev, base)
    men = sorted(real)
    print(f"TURN REACTION BY MAN — DFL, {len(files)} matches, {len(ev)} reactions, {len(men)} man-matches with {MIN_N}+")
    print("  within 1 s by distance bin: " + " / ".join(f"{100 * x:.0f}%" for x in base))
    vals = sorted(real.values())
    print(f"  his share within 1 s, over his distance mix: p10 {100 * vals[len(vals) // 10]:+.0f} · median "
          f"{100 * vals[len(vals) // 2]:+.0f} · p90 {100 * vals[9 * len(vals) // 10]:+.0f} points")
    rng = random.Random(2000)
    by_bin = collections.defaultdict(list)
    for j, (_, b, _) in enumerate(ev):
        by_bin[b].append(j)
    sds = []
    for _ in range(200):
        xs = [x for _, _, x in ev]
        for b, idx in by_bin.items():
            pool_ = [xs[j] for j in idx]
            rng.shuffle(pool_)
            for j, x in zip(idx, pool_):
                xs[j] = x
        sh = [(q, b, x) for (q, b, _), x in zip(ev, xs)]
        r = resid_shares(sh, base)
        sds.append(sd([r[q] for q in men if q in r]))
    sds.sort()
    real_sd = sd(vals)
    print(f"  spread (sd) of men's shares: real {100 * real_sd:.1f} points v shuffled (per-moment) {100 * sds[100]:.1f} "
          f"(p95 {100 * sds[190]:.1f}) → ratio {real_sd / sds[100]:.2f}; share of real variance that is the MAN "
          f"{max(0.0, 1 - (sds[100] / real_sd) ** 2) * 100:.0f}%")
    halves = collections.defaultdict(lambda: ([], []))
    for q, b, x in ev:
        h = halves[q]
        (h[0] if (len(h[0]) + len(h[1])) % 2 == 0 else h[1]).append((b, x))
    a1, a2, m1, m2 = [], [], [], []
    for q in men:
        h0, h1 = halves[q]
        a1.append(sum(fast(x) - base[b] for b, x in h0) / len(h0))
        a2.append(sum(fast(x) - base[b] for b, x in h1) / len(h1))
        m1.append(med([x for _, x in h0]))
        m2.append(med([x for _, x in h1]))
    print(f"  split half (his odd v even losses, across men): within-1-s share r = {corr(a1, a2):.2f}, median reaction "
          f"r = {corr(m1, m2):.2f}")
    top = sorted(men, key=lambda q: -real[q])[:max(1, len(men) // 10)]
    tf = [fast(x) for q, _, x in ev if q in set(top)]
    print(f"  fastest tenth of men: {100 * sum(tf) / len(tf):.0f}% of their reactions within 1 s "
          f"(everyone {100 * sum(fast(x) for _, _, x in ev) / len(ev):.0f}%)")
