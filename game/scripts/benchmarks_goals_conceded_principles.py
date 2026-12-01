#!/usr/bin/env python3
"""benchmarks_goals_conceded_principles.py — which DEFENDING principle broke on every PL 2015/16 goal.

    nice -n 10 python3 -I game/scripts/benchmarks_goals_conceded_principles.py ~/football-data/statsbomb/pl1516

Question: is our out-of-possession list of principles of play (game_play_principles, side defend/both) complete?
Method: every goal in the StatsBomb Premier League 2015/16 event data (380 matches) is walked back through the
scoring possession and tagged with (1) an ORIGIN bucket, (2) for open play / counters, the MECHANISM of the
assist / last action, (3) the defending PRINCIPLE(S) that broke, by the explicit RULES table below. If a real
share of open-play goals breaks none of our cards, that is a missing principle. Results are written up in
docs/goals-conceded-vs-principles.md. Data: StatsBomb Open Data, free with attribution to StatsBomb. FH original.

Coordinates: StatsBomb 120 x 80 yards, every event in the ACTING team's attacking direction (goal at x=120,
posts y=36/44). Distances are metres (120 x 80 scaled to 105 x 68, as the other benchmarks_statsbomb_* do).
"""
import collections, glob, json, math, os, sys

SX, SY = 105 / 120, 68 / 80
N_SET = float(__import__("os").environ.get("GOALS_N_SET", "15"))          # s: a set-piece restart that leads to the shot within this is a set-piece goal
COUNTER_S = 15.0      # s: regain → shot
COUNTER_PASSES = 5    # at most this many passes in a counter
LONG_M = 20.0         # m: long-range shot
FREE_M = 2.0          # m: shooter with no outfield defender this close = "free"
CENTRAL = (30.0, 50.0)  # y band of the central box corridor (goal-area width, 20 yd)
WIDE = (18.0, 62.0)   # outside this y band = wide channel (penalty-box width)

# ---------------------------------------------------------------------------------------------------------------
# RULES — mechanism → principles that broke. "current" = cards we have; "cand" = candidates under test.
# A rule may be CONDITIONAL on freeze-frame / pressure facts (see principles_for()). A goal whose rule yields
# no current card AND no candidate, where the rule says it should be judged, goes to the "ambiguous" bucket.
# Deny the shot is ALSO judged separately on every open-play goal as a "last line" flag (shooter unpressured or
# shooting lane open) — kept out of the mechanism coverage because it breaks on almost every goal by definition.
# ---------------------------------------------------------------------------------------------------------------
CURRENT = ["Pressure", "Cover", "Balance", "Compactness", "Delay", "Immediate regain", "Deny the shot",
           "Stop their progress", "Mark", "Defensive unity", "Keep our organisation", "Interception",
           "Rest defence"]
CAND = ["Close the passing lanes", "Protect the centre and the box"]
RULES = [
    # (mechanism, how detected, current cards, candidate cards, condition note)
    ("counter", "origin: open-play regain in scorer's own half, shot <=15 s, <=5 passes (or StatsBomb "
     "'From Counter' <=20 s)", ["Immediate regain", "Rest defence", "Delay"], [],
     "added on top of the last-action mechanism"),
    ("through_ball", "key pass pass.technique Through Ball", ["Cover", "Balance"], ["Close the passing lanes"],
     "always"),
    ("over_the_top", "key pass High, >=25 m, ends in the box, not a cross", ["Cover", "Balance"], [], "always"),
    ("cross", "key pass pass.cross or from the wide channel (y<18|y>62, x>=80) into the box",
     ["Mark", "Pressure", "Balance"], ["Protect the centre and the box"],
     "Mark if scorer free (no defender <2 m); Pressure if crosser not under_pressure; Balance if the shot is "
     "on the far side of the goal from the cross; candidate if shooter in central corridor; none of the "
     "current three → ambiguous"),
    ("cut_back", "key pass pass.cut_back", ["Mark"], ["Protect the centre and the box"],
     "Mark always (the runner into the cut-back zone was not tracked); candidate if shooter central"),
    ("between_lines", "a forward ground pass (>=10 m) in the last 10 s received in the hole (x 80-102, "
     "y 18-62), not one of the above", ["Compactness"], ["Close the passing lanes"],
     "always — event data cannot tell a big gap (Compactness) from an open lane (candidate)"),
    ("dribble", "shooter completed a Dribble in the last 10 s", ["Pressure", "Cover"], [], "always"),
    ("long_shot_free", "shot >20 m and not under_pressure", ["Pressure", "Deny the shot"], [], "always"),
    ("long_shot_pressed", "shot >20 m, under_pressure", [], [], "→ ambiguous (finish / keeper)"),
    ("box_pass", "other key pass ending in the box", ["Mark"], ["Protect the centre and the box"],
     "Mark if scorer free else ambiguous; candidate if shooter central"),
    ("rebound", "the attacking team shot in the previous 6 s, or a defender's clearance/block/keeper touch "
     "in our box in the previous 5 s, then the shot in the box", [], ["Protect the centre and the box"],
     "no current card covers the second ball in the box"),
    ("error_own_third", "defending team 'Error' event, or it lost the ball (bad pass, miscontrol, "
     "dispossessed, failed dribble) in its own third and the shot came <=15 s later", [], [],
     "in-possession error: no out-of-possession card (by design)"),
    ("other", "none of the above (scramble, solo, short pass outside the box)", [], [], "→ ambiguous"),
    ("set_piece", "penalty / direct FK / corner / indirect FK / throw-in <=15 s", [], [],
     "set-piece defending is not an open-play principle"),
]
RULE = {r[0]: r for r in RULES}


def secs(e):
    h, m, s = e["timestamp"].split(":")
    return e["period"] * 10000 + int(h) * 3600 + int(m) * 60 + float(s)


def dist(a, b):
    return math.hypot((a[0] - b[0]) * SX, (a[1] - b[1]) * SY)


def flip(p):
    return (120 - p[0], 80 - p[1])


def in_box(p):
    return p[0] >= 102 and 18 <= p[1] <= 62


def tri_contains(p, a, b, c):
    def s(p1, p2, p3):
        return (p1[0] - p3[0]) * (p2[1] - p3[1]) - (p2[0] - p3[0]) * (p1[1] - p3[1])
    d1, d2, d3 = s(p, a, b), s(p, b, c), s(p, c, a)
    return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))


def ff_facts(shot):
    """From shot.freeze_frame: nearest outfield defender (m), defenders in the shooter→posts triangle."""
    ff = shot["shot"].get("freeze_frame")
    if not ff: return None, None
    loc = shot["location"]
    defs = [f["location"] for f in ff if not f["teammate"] and f["position"]["name"] != "Goalkeeper"]
    near = min((dist(loc, d) for d in defs), default=99.0)
    between = sum(1 for d in defs if tri_contains(d, loc, (120, 36), (120, 44)))
    return near, between


SET_TYPES = {"Corner": "corner", "Free Kick": "indirect_fk", "Throw-in": "throw_in"}
LOSS_TYPES = ("Miscontrol", "Dispossessed")
CLEAR_TYPES = ("Clearance", "Block", "Goal Keeper")


def classify(ev, idx, si):
    """Tag the goal at ev[si]. Returns dict."""
    s = ev[si]; sh = s["shot"]; team = s["team"]["id"]; pos = s["possession"]; t_s = secs(s)
    out = {"tags": [], "flags": {}}
    stype = sh["type"]["name"]
    if stype == "Penalty":
        out["origin"] = "penalty"; out["pen_move"] = trace_penalty(ev, idx, si); return out
    if stype == "Free Kick": out["origin"] = "direct_fk"; return out
    pev = [e for e in ev[:si] if e["possession"] == pos]
    pp = s["play_pattern"]["name"]
    # set-piece restart within N_SET?
    for e in pev:
        if e["type"]["name"] == "Pass" and e["team"]["id"] == team and \
                e["pass"].get("type", {}).get("name") in SET_TYPES:
            # owner 12/01: a throw-in is a set piece only when it goes right into the box — the throw lands
            # there, or the very next pass (the flick-on / first touch) does; otherwise it is open play
            if e["pass"]["type"]["name"] == "Throw-in":
                nxt = [p for p in pev[pev.index(e) + 1:] if p["type"]["name"] == "Pass" and p["team"]["id"] == team][:1]
                if not (in_box(e["pass"].get("end_location", [0, 0]))
                        or (nxt and in_box(nxt[0]["pass"].get("end_location", [0, 0])))):
                    break
            if t_s - secs(e) <= N_SET:
                out["origin"] = SET_TYPES[e["pass"]["type"]["name"]]
                near, _ = ff_facts(s)
                out["sp_free"] = near is not None and near > FREE_M and not s.get("under_pressure")
                out["sp_head"] = sh["body_part"]["name"] == "Head"
                return out
            break
    # regain: first located action of the possession by the scoring team
    own = [e for e in pev if e["team"]["id"] == team and "location" in e
           and e["type"]["name"] not in ("Pressure", "Ball Receipt*")]
    start = own[0] if own else s
    restart = start["type"]["name"] == "Pass" and start["pass"].get("type", {}).get("name") in (
        "Goal Kick", "Kick Off", "Corner", "Free Kick", "Throw-in")
    dt = t_s - secs(start)
    npass = sum(1 for e in own if e["type"]["name"] == "Pass")
    sx = start["location"][0]
    counter = (not restart and pp in ("Regular Play", "From Counter", "From Keeper", "Other") and sx < 60
               and dt <= COUNTER_S and npass <= COUNTER_PASSES) or (pp == "From Counter" and dt <= 20)
    out["origin"] = "counter" if counter else "build_up"
    out["regain_x"] = sx; out["dt"] = round(dt, 1)
    if counter: out["tags"].append("counter")

    # error: defending team Error event in this or previous possession, or a loss in its own third → shot <=15 s
    err = False
    for e in ev[max(0, si - 60):si]:
        if e["type"]["name"] == "Error" and e["team"]["id"] != team and t_s - secs(e) <= 20: err = True
    if not err and not restart and sx >= 80 and dt <= 15:
        # what did the defending team do last before our regain? (skip pressures / receipts / fouls / our duel)
        j = idx[start["id"]] - 1
        while j >= 0 and (ev[j]["team"]["id"] == team or ev[j]["type"]["name"] in (
                "Pressure", "Ball Receipt*", "Foul Won", "Foul Committed")):
            j -= 1
        if j >= 0:
            d = ev[j]; dn = d["type"]["name"]
            if dn in LOSS_TYPES or dn == "Carry" or (dn == "Pass" and "outcome" in d["pass"]) or \
                    (dn == "Dribble" and d["dribble"].get("outcome", {}).get("name") == "Incomplete"):
                err = True
    loc = s["location"]
    near, between = ff_facts(s)
    up = bool(s.get("under_pressure"))
    sdist = dist(loc, (120, 40))
    out["flags"] = {"under_pressure": up, "near_def_m": None if near is None else round(near, 1),
                    "defs_in_lane": between, "central_box": in_box(loc) and CENTRAL[0] <= loc[1] <= CENTRAL[1],
                    "dist_m": round(sdist, 1), "header": sh["body_part"]["name"] == "Head"}
    free = (near is not None and near > FREE_M) and not up
    out["flags"]["free"] = free
    # last line: Deny the shot broke if shooter free or no outfield defender in the shooting lane
    out["flags"]["deny_shot_broke"] = free or between == 0
    if err: out["tags"].append("error_own_third"); return out

    # rebound / second ball
    for e in reversed(ev[max(0, si - 40):si]):
        if t_s - secs(e) > 6: break
        n = e["type"]["name"]
        if n == "Shot" and e["team"]["id"] == team:
            out["tags"].append("rebound"); return out
        if n in CLEAR_TYPES and e["team"]["id"] != team and "location" in e and in_box(flip(e["location"])) \
                and t_s - secs(e) <= 5 and in_box(loc):
            out["tags"].append("rebound"); return out

    kp = None
    if sh.get("key_pass_id"):
        kp = next((e for e in pev[::-1] if e["id"] == sh["key_pass_id"]), None)
    if kp is not None:
        p = kp["pass"]; a = kp["location"]; b = p.get("end_location", a)
        out["flags"]["passer_pressed"] = bool(kp.get("under_pressure"))
        if p.get("cut_back"): out["tags"].append("cut_back"); return out
        wide = (a[1] < WIDE[0] or a[1] > WIDE[1]) and a[0] >= 80 and in_box(b)
        if p.get("cross") or wide:
            out["tags"].append("cross"); out["cross_from_y"] = a[1]; return out
        if p.get("technique", {}).get("name") == "Through Ball" or p.get("through_ball"):
            out["tags"].append("through_ball"); return out
        if p.get("height", {}).get("name") == "High" and dist(a, b) >= 25 and in_box(b):
            out["tags"].append("over_the_top"); return out
    # dribble by the shooter in the last 10 s
    for e in pev[::-1]:
        if t_s - secs(e) > 10: break
        if e["type"]["name"] == "Dribble" and e.get("player", {}).get("id") == s["player"]["id"] and \
                e["dribble"].get("outcome", {}).get("name") == "Complete":
            out["tags"].append("dribble"); return out
    # pass into the hole in the last 10 s
    for e in pev[::-1]:
        if t_s - secs(e) > 10: break
        if e["type"]["name"] == "Pass" and e["team"]["id"] == team and "outcome" not in e["pass"] and \
                e["pass"].get("height", {}).get("name") == "Ground Pass":
            a = e["location"]; b = e["pass"]["end_location"]
            if 80 <= b[0] < 102 and WIDE[0] <= b[1] <= WIDE[1] and b[0] - a[0] >= 10 / SX:
                out["tags"].append("between_lines"); return out
    if sdist > LONG_M:
        out["tags"].append("long_shot_pressed" if up else "long_shot_free"); return out
    if kp is not None and in_box(kp["pass"].get("end_location", kp["location"])):
        out["tags"].append("box_pass"); return out
    out["tags"].append("other"); return out


# Owner 12/01: a penalty comes out of open play — trace it back to the move that WON it, and count the principle
# that broke there (the kick itself is only how the goal was scored).
PEN_RULES = {
    # move that won the penalty → (current cards that broke, note)
    "dribble":      (["Pressure", "Cover"], "the fouled man had just beaten a defender (Dribble Complete <=5 s)"),
    "through_ball": (["Cover", "Balance"], "fouled after a through ball / pass behind the line"),
    "cross":        (["Mark"], "fouled / handball on a cross into the box"),
    "set_piece":    ([], "foul or handball at a corner / free kick / throw-in (set-piece defending)"),
    "handball":     ([], "handball in open play, no clear move before it (ambiguous)"),
    "box_duel":     ([], "fouled receiving or in a duel in the box, no dribble or through ball before it (ambiguous)"),
    "unknown":      ([], "no foul event found before the penalty"),
}


def trace_penalty(ev, idx, si):
    """The move that won the penalty: the last penalty foul before the kick, and what the fouled side did just before."""
    s = ev[si]; team = s["team"]["id"]; foul = None
    for j in range(si - 1, max(-1, si - 400), -1):
        e = ev[j]; n = e["type"]["name"]
        if n == "Foul Committed" and e.get("foul_committed", {}).get("penalty") and e["team"]["id"] != team:
            foul = e; break
        if n == "Foul Won" and e.get("foul_won", {}).get("penalty") and e["team"]["id"] == team:
            foul = e; break
        if n == "Handball" and e["team"]["id"] != team:
            foul = e; break
    if foul is None: return "unknown"
    fi = idx[foul["id"]]; tf = secs(foul)
    pp = foul.get("play_pattern", {}).get("name", "")
    before = [e for e in ev[max(0, fi - 40):fi] if e.get("possession") == foul.get("possession")]
    for e in before[::-1]:   # a restart within 15 s → set piece
        if e["type"]["name"] == "Pass" and e["team"]["id"] == team and \
                e["pass"].get("type", {}).get("name") in ("Corner", "Free Kick", "Throw-in") and tf - secs(e) <= N_SET:
            return "set_piece"
    for e in before[::-1]:
        if tf - secs(e) > 5: break
        if e["type"]["name"] == "Dribble" and e["team"]["id"] == team and \
                e["dribble"].get("outcome", {}).get("name") == "Complete":
            return "dribble"
    for e in before[::-1]:
        if tf - secs(e) > 8: break
        if e["type"]["name"] == "Pass" and e["team"]["id"] == team:
            p = e["pass"]; a = e["location"]; b = p.get("end_location", a)
            if p.get("technique", {}).get("name") == "Through Ball" or p.get("through_ball"): return "through_ball"
            if p.get("cross") or ((a[1] < WIDE[0] or a[1] > WIDE[1]) and a[0] >= 80 and in_box(b)): return "cross"
            if p.get("height", {}).get("name") == "High" and dist(a, b) >= 25 and in_box(b): return "through_ball"
            break
    hb = foul["type"]["name"] == "Handball" or foul.get("foul_committed", {}).get("type", {}).get("name") == "Handball"
    return "handball" if hb else "box_duel"


def principles_for(g):
    """Return (current set, candidate set, ambiguous bool) for a classified goal."""
    cur, cand, amb = set(), set(), False
    f = g["flags"]
    for t in g["tags"]:
        if t == "counter":
            cur |= {"Immediate regain", "Rest defence", "Delay"}
        elif t in ("through_ball", "over_the_top", "dribble", "long_shot_free", "between_lines"):
            cur |= set(RULE[t][2]); cand |= set(RULE[t][3])
        elif t == "cross":
            c = set()
            if f.get("free"): c.add("Mark")
            if not f.get("passer_pressed"): c.add("Pressure")
            cy, sy = g.get("cross_from_y", 40), g["shot_y"]
            if (cy < 40 and sy > 44) or (cy > 40 and sy < 36): c.add("Balance")
            if f.get("central_box"): cand.add("Protect the centre and the box")
            if not c: amb = True
            cur |= c
        elif t == "cut_back":
            cur.add("Mark")
            if f.get("central_box"): cand.add("Protect the centre and the box")
        elif t == "box_pass":
            if f.get("free"): cur.add("Mark")
            else: amb = True
            if f.get("central_box"): cand.add("Protect the centre and the box")
        elif t == "rebound":
            cand.add("Protect the centre and the box")
        elif t in ("long_shot_pressed", "other"):
            amb = True
    return cur, cand, amb


def main():
    d = os.path.expanduser(sys.argv[1] if len(sys.argv) > 1 else "~/football-data/statsbomb/pl1516")
    goals = []
    for fn in sorted(glob.glob(os.path.join(d, "[0-9]*.json"))):
        mid = os.path.basename(fn)[:-5]
        with open(fn) as fh: ev = json.load(fh)
        ev.sort(key=lambda e: e["index"])
        idx = {e["id"]: i for i, e in enumerate(ev)}
        teams = [e["team"]["name"] for e in ev if e["type"]["name"] == "Starting XI"]
        for i, e in enumerate(ev):
            n = e["type"]["name"]
            if n == "Shot" and e["shot"]["outcome"]["name"] == "Goal":
                g = classify(ev, idx, i)
                g.update(match=mid, minute=e["minute"], scorer=e["team"]["name"],
                         conceded=next((t for t in teams if t != e["team"]["name"]), "?"),
                         shot_y=e["location"][1])
                goals.append(g)
            elif n == "Own Goal Against":
                goals.append({"origin": "own_goal", "tags": [], "flags": {}, "match": mid, "minute": e["minute"],
                              "conceded": e["team"]["name"],
                              "scorer": next((t for t in teams if t != e["team"]["name"]), "?")})
    SETP = ("penalty", "direct_fk", "corner", "indirect_fk", "throw_in")
    for g in goals:
        if g["origin"] in SETP: g["tags"] = ["set_piece"]
        g["cur"], g["cand"], g["amb"] = principles_for(g) if g["origin"] not in SETP + ("own_goal",) else (
            set(), set(), False)

    T = len(goals)
    pct = lambda n, d: f"{100 * n / d:.1f}%" if d else "-"
    print(f"# goals {T} (matches {len(set(g['match'] for g in goals))})\n")
    oc = collections.Counter(g["origin"] for g in goals)
    print("## Origin\n\n| origin | goals | % |\n|---|---:|---:|")
    for k, v in oc.most_common(): print(f"| {k} | {v} | {pct(v, T)} |")
    OP = [g for g in goals if g["origin"] in ("build_up", "counter")]
    nop = len(OP)
    print(f"\n## Mechanism (open play + counter, n={nop})\n\n| mechanism | goals | % | of which counter |\n"
          "|---|---:|---:|---:|")
    mc = collections.Counter(next(t for t in g["tags"] if t != "counter") for g in OP)
    for k, v in mc.most_common():
        cc = sum(1 for g in OP if k in g["tags"] and "counter" in g["tags"])
        print(f"| {k} | {v} | {pct(v, nop)} | {cc} |")
    print(f"\n## Principles that broke (open play + counter, n={nop}; a goal can break several)\n\n"
          "| principle | goals | % |\n|---|---:|---:|")
    pc = collections.Counter(p for g in OP for p in g["cur"] | g["cand"])
    for p in CURRENT + CAND:
        tag = " (candidate)" if p in CAND else ""
        print(f"| {p}{tag} | {pc.get(p, 0)} | {pct(pc.get(p, 0), nop)} |")
    print(f"| ambiguous | {sum(g['amb'] for g in OP)} | {pct(sum(g['amb'] for g in OP), nop)} |")
    ds = sum(1 for g in OP if g["flags"].get("deny_shot_broke"))
    print(f"\nLast line — Deny the shot broke (shooter free of pressure >{FREE_M} m, or no outfield defender in "
          f"the shooter→posts triangle): {ds} / {nop} = {pct(ds, nop)} "
          f"(freeze frame present on {sum(1 for g in OP if g['flags'].get('near_def_m') is not None)})")
    fr = sum(1 for g in OP if g["flags"].get("free")); ce = sum(1 for g in OP if g["flags"].get("central_box"))
    print(f"Shooter free: {fr} = {pct(fr, nop)}; shooter in central box corridor: {ce} = {pct(ce, nop)}; "
          f"zero defenders in lane: {sum(1 for g in OP if g['flags'].get('defs_in_lane') == 0)}")

    def cover(gs, label):
        n = len(gs)
        cur = sum(1 for g in gs if g["cur"])
        only_c = sum(1 for g in gs if not g["cur"] and g["cand"])
        amb = sum(1 for g in gs if not g["cur"] and not g["cand"] and g["amb"])
        none = sum(1 for g in gs if not g["cur"] and not g["cand"] and not g["amb"])
        print(f"| {label} | {n} | {cur} ({pct(cur, n)}) | {only_c} ({pct(only_c, n)}) | {amb} ({pct(amb, n)})"
              f" | {none} ({pct(none, n)}) |")
    print("\n## Coverage (mechanism rules; Deny-the-shot last-line flag NOT counted)\n\n"
          "| set | goals | >=1 current card | ONLY candidates | ambiguous only | no card, no candidate |\n"
          "|---|---:|---:|---:|---:|---:|")
    cover(goals, "all goals (incl. set pieces, own goals)")
    cover([g for g in goals if g["origin"] != "own_goal"], "excl. own goals")
    cover(OP, "open play + counter")
    cover([g for g in OP if g["origin"] == "build_up"], "build-up only")
    cover([g for g in OP if g["origin"] == "counter"], "counter only")
    nn = collections.Counter(next(t for t in g["tags"] if t != "counter") for g in OP
                             if not g["cur"] and not g["cand"] and not g["amb"])
    oc2 = collections.Counter(next(t for t in g["tags"] if t != "counter") for g in OP
                              if not g["cur"] and g["cand"])
    print(f"\nOpen-play no-card goals by mechanism: {dict(nn)}")
    print(f"Open-play ONLY-candidate goals by mechanism: {dict(oc2)}")
    amb_m = collections.Counter(next(t for t in g["tags"] if t != "counter") for g in OP
                                if not g["cur"] and not g["cand"] and g["amb"])
    print(f"Open-play ambiguous-only goals by mechanism: {dict(amb_m)}")
    cand_any = collections.Counter(p for g in OP for p in g["cand"])
    print(f"Candidate tagged at all (open play): {dict(cand_any)}")
    ab = sum(1 for g in OP if g["amb"] and not g["cur"] and not g["cand"] and g["flags"].get("deny_shot_broke"))
    print(f"Ambiguous-only goals where the last-line flag still says Deny the shot broke: {ab}")
    cr = [g for g in OP if "cross" in g["tags"]]
    print(f"Crosses: n={len(cr)} header {sum(g['flags'].get('header', False) for g in cr)}, "
          f"scorer free {sum(bool(g['flags'].get('free')) for g in cr)}, "
          f"crosser unpressed {sum(not g['flags'].get('passer_pressed') for g in cr)}, "
          f"central {sum(bool(g['flags'].get('central_box')) for g in cr)}")
    kpp = [g for g in OP if "passer_pressed" in g["flags"]]
    print(f"Key passer under_pressure: {sum(g['flags']['passer_pressed'] for g in kpp)} / {len(kpp)}")
    sp = [g for g in goals if g["origin"] in ("corner", "indirect_fk", "throw_in")]
    print(f"Set-piece (corner / indirect FK / throw-in) goals {len(sp)}: scorer free of a defender <{FREE_M} m "
          f"{sum(1 for g in sp if g.get('sp_free'))}, headers {sum(1 for g in sp if g.get('sp_head'))}")

    pens = [g for g in goals if g["origin"] == "penalty"]
    pm = collections.Counter(g.get("pen_move", "unknown") for g in pens)
    print(f"\n## Penalties traced to the move that won them (n={len(pens)})\n\n| move | penalties | % | cards that broke |\n|---|---:|---:|---|")
    for k, v in pm.most_common():
        print(f"| {k} | {v} | {pct(v, len(pens))} | {', '.join(PEN_RULES[k][0]) or '—'} |")
    pen_cov = sum(1 for g in pens if PEN_RULES[g.get("pen_move", "unknown")][0])
    op_cur = sum(1 for g in OP if g["cur"])
    open_pens = [g for g in pens if g.get("pen_move") != "set_piece"]
    print(f"\nPenalties on a current card: {pen_cov} / {len(pens)} ({pct(pen_cov, len(pens))}); from a set piece: "
          f"{pm.get('set_piece', 0)}. Open play + counter + open-play penalties: {nop + len(open_pens)} goals, "
          f"on >=1 current card {op_cur + pen_cov} ({pct(op_cur + pen_cov, nop + len(open_pens))}) v "
          f"{pct(op_cur, nop)} without penalties.")
    for k in pm:
        ex = [g for g in pens if g.get("pen_move") == k][:5]
        print(f"- **pen:{k}** ({pm[k]}): " + "; ".join(f"{g['match']} {g['minute']}' {g['scorer']} v {g['conceded']}" for g in ex))

    print("\n## Examples (5 per bucket)\n")
    groups = collections.OrderedDict()
    for g in goals:
        groups.setdefault("origin:" + g["origin"], []).append(g)
    for g in OP:
        groups.setdefault("mech:" + next(t for t in g["tags"] if t != "counter"), []).append(g)
    for g in OP:
        if not g["cur"] and g["cand"]: groups.setdefault("only-candidate", []).append(g)
        if not g["cur"] and not g["cand"] and not g["amb"]: groups.setdefault("no-card", []).append(g)
    for k, gs in groups.items():
        ex = "; ".join(f"{g['match']} {g['minute']}' {g['scorer']} v {g['conceded']}" for g in gs[::max(1, len(gs) // 5)][:5])
        print(f"- **{k}** ({len(gs)}): {ex}")


if __name__ == "__main__":
    main()
