#!/usr/bin/env python3
"""benchmarks_sim_goals_vs_real.py — HOW our sim's goals are scored next to PL 2015/16, mechanism by mechanism.

    GAME_GOAL_TRACE=/path/gt.txt fh-game-match 20 90          # one trace file per harness run
    nice -n 10 python3 -I game/scripts/benchmarks_sim_goals_vs_real.py gt1.txt [gt2.txt ...] \
        [--real ~/football-data/statsbomb/pl1516] [--real-cache /tmp/real_goals.json]

Real side: benchmarks_goals_conceded_principles.py (imported: same thresholds, same rule order, same box /
corridor / wide-channel geometry). Sim side: fh-game-match's GAME_GOAL_TRACE stream (record only), one line per
executed action (World::actionLog), ownership change, restart and goal:

    M <match> <seed> <home>|<away> <half_x> <half_y>
    A <tick> <slot> <team> <done> <act> <restart> <why> <from x y> <to x y> <speed> <rise> <die> <beyond_line>
      <first_time> <ok> <keeper> <nearest outfield opponent m> <outfield opponents in the actor→posts triangle> <pressed>
    O <tick> <slot> <team> <x> <y>         the ball's owner changed side
    T <tick> <slot> <team> <x> <y>         a take-on done (the harness's own cut: 1 m past a man goal-side in his cone)
    E <tick> <type> <team> <x> <y> <last kick team>   Goal=1 ThrowIn=2 GoalKick=3 Corner=4 Kickoff=5 Offside=10
                                                       FreeKick=12 Penalty=13 DropBall=14

Every sim position is turned into StatsBomb's frame (120 x 80, the acting side attacking x=120) so the real script's
in_box / dist / CENTRAL / WIDE apply unchanged. What the sim cannot give the same way (an approximation each, see
SIM_NOTES): StatsBomb's under_pressure (here: an outfield opponent within 2 m, or within 4.5 m closing at 1 m/s+,
the harness's pressure cut), pass.cross (here: the brain's Why::Cross OR the real wide-channel rule), Through Ball
(here: the brain's Why::InBehind, as the harness's §8.265 key-pass cut, or TechniqueOf's pass-through = weighted to
die past their second-last man), cut_back (here: from x >= 108
outside the goal-area width, played back, along the ground, into the box), 'Error' events (none in the sim: only
the own-third loss rule), 'From Counter' play pattern (none: only the regain rule). FH original.
"""
import collections, json, math, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import benchmarks_goals_conceded_principles as R   # noqa: E402

TICK = 30.0
# Done (core/World.hpp)
KICK, THROW, HEADPASS, HEADGOAL, HEADCLEAR, HEADNOD, TKL_WON, TKL_LOST, RECEIVE, INTERCEPT, BLOCK, SAVE = range(12)
# Action
GROUND, LOFT, SHORT, SHOT = 1, 2, 3, 4
# MatchEventType
E_GOAL, E_THROW, E_GK, E_CORNER, E_KO, E_OFFSIDE, E_FK, E_PEN, E_DROP, E_OPEN = 1, 2, 3, 4, 5, 10, 12, 13, 14, 7
RESTART_KINDS = (E_THROW, E_GK, E_CORNER, E_KO, E_FK, E_PEN, E_DROP, E_OFFSIDE)
# Why (ai/Orders.hpp)
W_SHOOT, W_CROSS, W_CLEAR, W_PUNT, W_INBEHIND = 1, 3, 5, 6, 18
SET_OF = {E_CORNER: "corner", E_FK: "indirect_fk", E_OFFSIDE: "indirect_fk", E_THROW: "throw_in"}
PASSES = (KICK, THROW, HEADPASS, HEADNOD)
SIM_NOTES = "pressure = opp <2 m or <4.5 m closing 1 m/s+; cross = Why::Cross or wide rule; through = Why::InBehind or die+beyond_line (§8.265 / TechniqueOf)"
OPEN_MECHS = ["cross", "box_pass", "rebound", "through_ball", "error_own_third", "other", "long_shot_free",
              "between_lines", "dribble", "cut_back", "over_the_top", "long_shot_pressed"]
ORIGINS = ["build_up", "counter", "corner", "indirect_fk", "throw_in", "direct_fk", "penalty", "own_goal"]


def load(paths):
    """→ list of matches: dict(hx, hy, items=[(tick, kind, fields...)])"""
    ms = []
    for p in paths:
        cur = None
        with open(p) as fh:
            for ln in fh:
                f = ln.split()
                if not f: continue
                if f[0] == "M":
                    cur = {"id": f"{os.path.basename(p)}:{f[1]}", "seed": f[2], "teams": " ".join(f[3:-2]).split("|"),
                           "hx": float(f[-2]), "hy": float(f[-1]), "it": []}
                    ms.append(cur)
                elif cur is None: continue
                elif f[0] == "A":
                    v = f[1:]
                    cur["it"].append({"k": int(v[0]), "t": "A", "slot": int(v[1]), "team": int(v[2]), "done": int(v[3]),
                                      "act": int(v[4]), "restart": int(v[5]), "why": int(v[6]),
                                      "x": float(v[7]), "y": float(v[8]), "tx": float(v[9]), "ty": float(v[10]),
                                      "speed": float(v[11]), "rise": float(v[12]), "die": v[13] == "1",
                                      "beyond": v[14] == "1", "ft": v[15] == "1", "ok": v[16] == "1",
                                      "gk": v[17] == "1", "nd": float(v[18]), "lane": int(v[19]), "up": v[20] == "1"})
                elif f[0] in ("O", "T"):
                    cur["it"].append({"k": int(f[1]), "t": f[0], "slot": int(f[2]), "team": int(f[3]),
                                      "x": float(f[4]), "y": float(f[5])})
                elif f[0] == "E":
                    cur["it"].append({"k": int(f[1]), "t": "E", "type": int(f[2]), "team": int(f[3]),
                                      "x": float(f[4]), "y": float(f[5]), "lkt": int(f[6])})
    for m in ms:   # free kicks, kick-offs, drop balls (and some penalties) are taken as a live ball: the World's record
        pend = None    # says open play. The restart is the next touch after the award, by the side awarded it.
        for a in m["it"]:
            if a["t"] == "E" and a["type"] in RESTART_KINDS: pend = (a["type"], a["team"]); continue
            if a["t"] == "E" and a["type"] == E_GOAL: pend = None; continue
            if a["t"] != "A" or pend is None: continue
            if a["team"] == pend[1] and a["done"] in (KICK, THROW, HEADPASS) and a["restart"] == E_OPEN:
                a["restart"] = pend[0]; a["restart_inferred"] = True
            pend = None
    return ms


def sb(m, team, x, y):
    """Sim metres (team 0 attacks +x) → StatsBomb yards in `team`'s attacking frame."""
    sg = 1.0 if team == 0 else -1.0
    return ((x * sg + m["hx"]) / (2 * m["hx"]) * 120.0, (y * sg + m["hy"]) / (2 * m["hy"]) * 80.0)


def is_shot(a):
    return a["t"] == "A" and ((a["done"] == KICK and a["act"] == SHOT) or a["done"] == HEADGOAL)


def is_pass(a):
    return a["t"] == "A" and a["done"] in PASSES and not is_shot(a) and a["why"] not in (W_CLEAR,)


def classify(m, gi):
    it = m["it"]; ge = it[gi]; team = ge["team"]; kg = ge["k"]
    out = {"tags": [], "flags": {}, "match": m["id"], "minute": round(kg / TICK / 60), "teams": m["teams"]}
    prev = it[:gi]
    # own goal: the last touch before the goal was by the side that conceded (a kick, header, receive, interception
    # — anything but its keeper's save), or a block with no shot by the scorers in the 2 s before
    last = next((a for a in reversed(prev) if a["t"] == "A" and a["done"] not in (TKL_WON, TKL_LOST)), None)
    shot = next((a for a in reversed(prev) if is_shot(a) and a["team"] == team and kg - a["k"] <= 3 * TICK), None)
    if last is not None and last["team"] != team and last["done"] != SAVE and (last["done"] != BLOCK or shot is None):
        out["origin"] = "own_goal"; return out
    out["shot_kind"] = "shot"
    if shot is None:   # no shot: it went in off the scorers' last touch — a pass / cross, or the ball off a man's body
        shot = next((a for a in reversed(prev) if a["t"] == "A" and a["team"] == team and a["done"] in
                     (KICK, THROW, HEADPASS, HEADGOAL, HEADNOD, HEADCLEAR, RECEIVE, INTERCEPT)), None)
        if shot is None: out["origin"] = "own_goal"; return out
        out["shot_kind"] = "off a receive" if shot["done"] in (RECEIVE, INTERCEPT) else "a pass / cross that went in"
    t_s = shot["k"] / TICK
    if shot["restart"] == E_PEN: out["origin"] = "penalty"; return out
    if shot["restart"] in (E_FK, E_OFFSIDE) and (shot["act"] == SHOT or out["shot_kind"] != "shot"):
        out["origin"] = "direct_fk"; return out   # struck at goal, or a free kick that went straight in
    if shot["restart"] in SET_OF: out["origin"] = SET_OF[shot["restart"]]; return out   # a corner / throw straight in
    si = it.index(shot)
    # the possession: back to the last moment the other side owned the ball or was given a restart
    p0 = 0
    for j in range(si - 1, -1, -1):
        a = it[j]
        if (a["t"] == "O" and a["team"] != team) or (a["t"] == "E" and a["type"] in RESTART_KINDS and a["team"] != team) \
                or (a["t"] == "E" and a["type"] == E_GOAL):
            p0 = j + 1; break
    pev = it[p0:si]

    def end_of(a):
        """A pass's end: where the next touch / owner was (StatsBomb's end_location = where it was received)."""
        j = it.index(a) + 1
        while j < len(it) and it[j]["t"] not in ("A", "O"): j += 1
        if j >= len(it): return sb(m, team, a["tx"], a["ty"])
        return sb(m, team, it[j]["x"], it[j]["y"])

    # set-piece restart within N_SET: the first restart kick of the possession by the scorers
    for a in pev:
        if a["t"] == "A" and a["team"] == team and a["restart"] in SET_OF:
            if a["restart"] == E_THROW:
                nxt = [p for p in pev[pev.index(a) + 1:] if is_pass(p) and p["team"] == team][:1]
                if not (R.in_box(end_of(a)) or (nxt and R.in_box(end_of(nxt[0])))):
                    break
            if t_s - a["k"] / TICK <= R.N_SET:
                out["origin"] = SET_OF[a["restart"]]
                out["sp_free"] = shot["nd"] > R.FREE_M and not shot["up"]
                out["sp_head"] = shot["done"] == HEADGOAL
                return out
            break
    # regain: the scorers' first control / action of the possession
    own = [a for a in pev if a["team"] == team and (a["t"] == "O" or (a["t"] == "A" and a["done"] not in (TKL_LOST,)))]
    start = own[0] if own else shot
    first_a = next((a for a in own if a["t"] == "A"), shot)
    restart = first_a["t"] == "A" and first_a["restart"] in RESTART_KINDS and first_a["k"] - start["k"] <= 2 * TICK
    if restart: start = first_a
    sxy = sb(m, team, start["x"], start["y"]); sx = sxy[0]
    dt = t_s - start["k"] / TICK
    npass = sum(1 for a in own if is_pass(a))
    counter = not restart and sx < 60 and dt <= R.COUNTER_S and npass <= R.COUNTER_PASSES
    out["origin"] = "counter" if counter else "build_up"
    out["regain_x"] = round(sx, 1); out["dt"] = round(dt, 1)
    if counter: out["tags"].append("counter")
    # error: the defenders' last act before our regain was a loss on the ball (pass / carry / receive), in their
    # third (our regain at x >= 80), shot within 15 s
    err = False
    if not restart and sx >= 80 and dt <= 15:
        j = it.index(start) - 1
        while j >= 0 and (it[j]["t"] in ("E", "T") or it[j]["team"] == team): j -= 1
        if j >= 0:
            d = it[j]
            clear = d["t"] == "A" and (d["done"] in (HEADCLEAR, HEADNOD, BLOCK, SAVE, TKL_LOST) or
                                       (d["done"] == KICK and (d["why"] in (W_CLEAR,) or d["act"] == SHOT)))
            err = not clear
    loc = sb(m, team, shot["x"], shot["y"])
    up = shot["up"]; near = shot["nd"]; between = shot["lane"]
    sdist = R.dist(loc, (120, 40))
    out["shot_y"] = loc[1]
    out["flags"] = {"under_pressure": up, "near_def_m": round(near, 1), "defs_in_lane": between,
                    "central_box": R.in_box(loc) and R.CENTRAL[0] <= loc[1] <= R.CENTRAL[1],
                    "dist_m": round(sdist, 1), "header": shot["done"] == HEADGOAL}
    free = near > R.FREE_M and not up
    out["flags"]["free"] = free
    out["flags"]["deny_shot_broke"] = free or between == 0
    if err: out["tags"].append("error_own_third"); return out
    # rebound / second ball (all events, not just the possession)
    for a in reversed(it[:si]):
        if t_s - a["k"] / TICK > 6: break
        if a["t"] != "A": continue
        if is_shot(a) and a["team"] == team:
            out["tags"].append("rebound"); return out
        dclear = a["done"] in (BLOCK, SAVE, HEADCLEAR) or (a["done"] == KICK and a["why"] in (W_CLEAR, W_PUNT)) or a["gk"]
        if dclear and a["team"] != team and R.in_box(sb(m, team, a["x"], a["y"])) and t_s - a["k"] / TICK <= 5 \
                and R.in_box(loc):
            out["tags"].append("rebound"); return out
    # key pass: the scorers' last pass before the shot, by another man, no defender's touch after it
    kp = None
    for a in reversed(pev):
        if a["t"] != "A": continue
        if a["team"] != team:
            if a["done"] in (TKL_LOST,): continue
            break
        if is_pass(a):
            if a["slot"] != shot["slot"]: kp = a
            break
    if kp is not None:
        a = sb(m, team, kp["x"], kp["y"]); b = end_of(kp)
        out["flags"]["passer_pressed"] = kp["up"]
        ground = kp["act"] in (GROUND, SHORT) and kp["rise"] < 1.5
        if a[0] >= 108 and not (30 <= a[1] <= 50) and b[0] < a[0] and ground and R.in_box(b):
            out["tags"].append("cut_back"); return out
        wide = (a[1] < R.WIDE[0] or a[1] > R.WIDE[1]) and a[0] >= 80 and R.in_box(b)
        if kp["why"] == W_CROSS or wide:
            out["tags"].append("cross"); out["cross_from_y"] = a[1]; return out
        if kp["why"] == W_INBEHIND or (kp["die"] and kp["beyond"]):   # the harness's through ball (§8.265) or TechniqueOf's
            out["tags"].append("through_ball"); return out
        if (kp["act"] == LOFT or kp["rise"] > 3) and R.dist(a, b) >= 25 and R.in_box(b):
            out["tags"].append("over_the_top"); return out
    for a in reversed(pev):
        if t_s - a["k"] / TICK > 10: break
        if a["t"] == "T" and a["slot"] == shot["slot"]:
            out["tags"].append("dribble"); return out
    for i in range(len(pev) - 1, -1, -1):
        a = pev[i]
        if t_s - a["k"] / TICK > 10: break
        if is_pass(a) and a["team"] == team and a["act"] in (GROUND, SHORT) and a["rise"] < 1.5:
            nxt = next((q for q in pev[i + 1:] if q["t"] in ("A", "O")), shot)
            if nxt["team"] != team: continue
            pa = sb(m, team, a["x"], a["y"]); pb = end_of(a)
            if 80 <= pb[0] < 102 and R.WIDE[0] <= pb[1] <= R.WIDE[1] and pb[0] - pa[0] >= 10 / R.SX:
                out["tags"].append("between_lines"); return out
    if sdist > R.LONG_M:
        out["tags"].append("long_shot_pressed" if up else "long_shot_free"); return out
    if kp is not None and R.in_box(end_of(kp)):
        out["tags"].append("box_pass"); return out
    out["tags"].append("other"); return out


def real_goals(d):
    import glob
    goals = []
    for fn in sorted(glob.glob(os.path.join(os.path.expanduser(d), "[0-9]*.json"))):
        with open(fn) as fh: ev = json.load(fh)
        ev.sort(key=lambda e: e["index"])
        idx = {e["id"]: i for i, e in enumerate(ev)}
        for i, e in enumerate(ev):
            n = e["type"]["name"]
            if n == "Shot" and e["shot"]["outcome"]["name"] == "Goal":
                g = R.classify(ev, idx, i); g["shot_y"] = e["location"][1]; goals.append(g)
            elif n == "Own Goal Against":
                goals.append({"origin": "own_goal", "tags": [], "flags": {}})
    return goals


def mech(g):
    return next(t for t in g["tags"] if t != "counter")


def main():
    args = sys.argv[1:]
    real_dir = "~/football-data/statsbomb/pl1516"
    if "--real" in args:
        i = args.index("--real"); real_dir = args[i + 1]; del args[i:i + 2]
    cache = None
    if "--real-cache" in args:   # the real side takes a minute+; keep its classified goals in a JSON file
        i = args.index("--real-cache"); cache = args[i + 1]; del args[i:i + 2]
    nmatch = sum(1 for p in args for ln in open(p) if ln.startswith("M "))
    sim = []
    for m in load(args):
        for i, a in enumerate(m["it"]):
            if a["t"] == "E" and a["type"] == E_GOAL and a["team"] < 2:
                sim.append(classify(m, i))
    if cache and os.path.exists(cache):
        with open(cache) as fh: real = json.load(fh)
    else:
        real = real_goals(real_dir)
        if cache:
            with open(cache, "w") as fh:
                json.dump([{k: g[k] for k in ("origin", "tags", "flags", "shot_y", "cross_from_y", "sp_free", "sp_head")
                            if k in g} for g in real], fh)
    pct = lambda n, d: 100.0 * n / d if d else 0.0

    def table(title, keys, rk, sk, rn, sn):
        print(f"\n## {title}\n\n| bucket | real n | real % | sim n | sim % | sim/real (share) | sim/real (a match) |\n"
              "|---|---:|---:|---:|---:|---:|---:|")
        for k in keys:
            r, s = rk.get(k, 0), sk.get(k, 0)
            rp, sp = pct(r, rn), pct(s, sn)
            ratio = f"{sp / rp:.2f}" if rp else "-"
            flag = " **" if rp and (sp / rp < 0.67 or sp / rp > 1.5) else ""
            pm = f"{(s / max(1, nmatch)) / (r / 380):.2f}" if r else "-"
            print(f"| {k} | {r} | {rp:.1f}% | {s} | {sp:.1f}% | {ratio}{flag} | {pm} |")
        print(f"| total | {rn} | | {sn} | | | {(sn / max(1, nmatch)) / (rn / 380):.2f} |")

    print(f"# Sim goals vs PL 2015/16 — sim {len(sim)} goals in {nmatch} matches ({len(sim) / max(1, nmatch):.2f}/match;"
          f" real {len(real)} in 380 = {len(real) / 380:.2f}/match). GOALS_N_SET={R.N_SET:g} s. Sim approximations: {SIM_NOTES}")
    table("Origin (all goals)", ORIGINS, collections.Counter(g["origin"] for g in real),
          collections.Counter(g["origin"] for g in sim), len(real), len(sim))
    rop = [g for g in real if g["origin"] in ("build_up", "counter")]
    sop = [g for g in sim if g["origin"] in ("build_up", "counter")]
    table("Mechanism (open play + counter)", OPEN_MECHS, collections.Counter(mech(g) for g in rop),
          collections.Counter(mech(g) for g in sop), len(rop), len(sop))

    MERGE = {"ball in behind (through_ball + over_the_top)": ("through_ball", "over_the_top"),
             "long shot (free + pressed)": ("long_shot_free", "long_shot_pressed")}
    merged = lambda gs: collections.Counter(k for g in gs for k, v in MERGE.items() if mech(g) in v)
    table("Merged rows (the sim's pressure and lofted-through-ball flags are not StatsBomb's)", list(MERGE),
          merged(rop), merged(sop), len(rop), len(sop))

    def facts(gs, allg):
        n = max(1, len(gs)); cr = [g for g in gs if "cross" in g["tags"]]
        sp = [g for g in allg if g["origin"] in ("corner", "indirect_fk", "throw_in")]
        return [("open play: shooter free (no opp <2 m, unpressed)", sum(bool(g["flags"].get("free")) for g in gs), n),
                ("open play: nearest outfield defender > 2 m", sum(1 for g in gs if (g["flags"].get("near_def_m") or 0) > R.FREE_M), n),
                ("open play: no outfield defender in the shooter-posts triangle", sum(1 for g in gs if g["flags"].get("defs_in_lane") == 0), n),
                ("open play: shot from central box corridor", sum(bool(g["flags"].get("central_box")) for g in gs), n),
                ("open play: headed goals", sum(bool(g["flags"].get("header")) for g in gs), n),
                ("open play: shot >20 m", sum(1 for g in gs if g["flags"].get("dist_m", 0) > R.LONG_M), n),
                ("crosses: headed", sum(bool(g["flags"].get("header")) for g in cr), max(1, len(cr))),
                ("crosses: shot far side of goal from the cross", sum(1 for g in cr if (g.get("cross_from_y", 40) < 40 and g["shot_y"] > 44) or (g.get("cross_from_y", 40) > 40 and g["shot_y"] < 36)), max(1, len(cr))),
                ("counters (of open play)", sum(1 for g in gs if g["origin"] == "counter"), n)], sp

    rf, rsp = facts(rop, real); sf, ssp = facts(sop, sim)
    print("\n## Shot facts\n\n| fact | real | sim |\n|---|---:|---:|")
    for (lab, rn_, rd), (_, sn_, sd) in zip(rf, sf):
        print(f"| {lab} | {rn_}/{rd} = {pct(rn_, rd):.0f}% | {sn_}/{sd} = {pct(sn_, sd):.0f}% |")
    for lab, gs in (("real", rsp), ("sim", ssp)):
        print(f"\nSet pieces (corner / indirect FK / throw-in into box) {lab}: n={len(gs)}, headers "
              f"{sum(1 for g in gs if g.get('sp_head'))}, scorer free {sum(1 for g in gs if g.get('sp_free'))}")
    sk = collections.Counter(g.get("shot_kind") for g in sim if g["origin"] != "own_goal")
    print(f"\nSim goals by the scorers' last touch (no own goals): {dict(sk)}")
    print("\n## Sim goals, one line each\n")
    for g in sim:
        t = "/".join(g["tags"]) or "-"
        f = g["flags"]
        print(f"- {g['match']} {g['minute']}' {'|'.join(g['teams'])}: {g['origin']} {t} regain_x={g.get('regain_x')} "
              f"dt={g.get('dt')} dist={f.get('dist_m')} near={f.get('near_def_m')} up={f.get('under_pressure')} "
              f"head={f.get('header')} last={g.get('shot_kind')}")


if __name__ == "__main__":
    main()
