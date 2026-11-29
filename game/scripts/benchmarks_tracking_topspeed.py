"""game/scripts/benchmarks_tracking_topspeed.py — each real player's TOP SPEED, for fitting the pace rating's spread
(mig 5093: game_rating_effects pace → max_speed_mps, per point off 70). Owner 11/28: the 2015/16 stats "have baked in
that teams and players are diff ratings" — so the engine's one top speed is the average man's, and the spread across
men is what a rating must reproduce.

Source: DFL/IDSSE open tracking (Bassek et al. 2025, 7 Bundesliga matches, 25 Hz) [DFL]. A man's top speed = the
highest 1-second average speed he reached (25 frames apart), men with 30+ minutes only. Prints p10 / p25 / p50 / p75 /
p90 overall and by role, and the per-point slope that maps ratings 55 … 85 (the catalogue's p10 … p90) onto them.
"""
import collections, glob, os, re, statistics, sys, multiprocessing
sys.path.insert(0, "/srv/footballhome/game/scripts")
import benchmarks_tracking as bt

ROLE = {"TW": "GK", "IVL": "CB", "IVR": "CB", "IVZ": "CB", "LV": "FB", "RV": "FB", "DML": "CM", "DMR": "CM", "DMZ": "CM",
        "DLM": "CM", "DRM": "CM", "ZO": "AM", "OLM": "WIDE", "ORM": "WIDE", "LM": "WIDE", "RM": "WIDE", "HL": "WIDE",
        "HR": "WIDE", "LA": "WIDE", "RA": "WIDE", "STL": "ST", "STR": "ST", "STZ": "ST"}

def one(pos_path):
    d = os.path.dirname(pos_path); mid = pos_path.rsplit("_", 1)[1]
    info_p = glob.glob(os.path.join(d, f"DFL_02_01_matchinformation_*_{mid}"))[0]
    pos_of = dict(re.findall(r'<Player PersonId="([^"]+)"[^>]*PlayingPosition="([^"]+)"', open(info_p, encoding="utf8").read()))
    set_re = re.compile(r'TeamId="([^"]+)".*PersonId="([^"]+)"')
    out = []; cur = None; buf = []
    def flush():
        if cur is None or len(buf) < 25 * 60 * 10: return
        best = 0.0
        for i in range(25, len(buf)):
            (x0, y0), (xm, ym), (x1, y1) = buf[i - 25], buf[i - 12], buf[i]
            v = ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
            if v <= best or v >= 10.8: continue   # past 10.8 m/s (39 km/h) = a tracking glitch, never a man
            v1 = ((xm - x0) ** 2 + (ym - y0) ** 2) ** 0.5 / 0.52; v2 = ((x1 - xm) ** 2 + (y1 - ym) ** 2) ** 0.5 / 0.48
            if abs(v1 - v2) < 1.5: best = v       # a real sprint is smooth: both halves of the second agree
        out.append((cur, ROLE.get(pos_of.get(cur, ""), "?"), best, len(buf)))
    for line in open(pos_path, encoding="utf8", buffering=1 << 22):
        s = line.lstrip()
        if s.startswith("<FrameSet "):
            flush()
            tid, pid = set_re.search(s).groups()
            cur = None if tid.upper() == "BALL" else pid; buf = []
        elif cur is not None and s.startswith("<Frame "):
            a = s.split('"'); buf.append((float(a[5]), float(a[7])))
    flush()
    return out

def q(v, p): v = sorted(v); return v[min(len(v) - 1, int(p * len(v)))]

if __name__ == "__main__":
    files = sorted(glob.glob(os.path.expanduser("~/football-data/dfl_idsse/DFL_04_03_positions_raw_observed_*")))
    with multiprocessing.Pool(2) as pool: per_file = pool.map(one, files)
    rows = []
    for f in per_file:   # one top speed a man a match: his best over both halves, 30+ min played
        best = {}; frames = collections.Counter(); role = {}
        for pid, r, v, n in f:
            best[pid] = max(best.get(pid, 0), v); frames[pid] += n; role[pid] = r
        rows += [(role[p], best[p]) for p in best if frames[p] >= 25 * 60 * 30]
    outfield = [v for r, v in rows if r != "GK"]
    print(f"TOP SPEED (DFL, {len(files)} matches, men with 30+ min: {len(outfield)} outfield man-matches)")
    print("  outfield p10 / p25 / p50 / p75 / p90 m/s: " + " / ".join(f"{q(outfield, p):.2f}" for p in (.1, .25, .5, .75, .9)))
    by = collections.defaultdict(list)
    for r, v in rows: by[r].append(v)
    for r in ("CB", "FB", "CM", "AM", "WIDE", "ST", "GK"):
        if by[r]: print(f"  {r:5} n {len(by[r]):3}  p10 {q(by[r], .1):.2f}  p50 {q(by[r], .5):.2f}  p90 {q(by[r], .9):.2f}")
    slope = (q(outfield, .9) - q(outfield, .1)) / (85 - 55)
    print(f"  pace per point (ratings 55 … 85 = p10 … p90): {slope:.4f} m/s; a 70 = {q(outfield, .5):.2f} m/s (the median man)")
