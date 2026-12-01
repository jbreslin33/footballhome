#!/usr/bin/env python3
# game/scripts/benchmarks_statsbomb_techniques.py — every MEASURABLE technique (game_techniques code) in the real PL 2015/16
# events (StatsBomb Open Data): how often a team does it a match, how often it comes off, and each PLAYER's own count and
# success — the real number behind his rating for that technique (owner 11/30: "every action a player can do needs a
# rating"; the census found 385 action types over 1.3 M events). Techniques StatsBomb does not tell apart (sole receive,
# step-over …) are not here: they take their parent's rating until a source measures them.
# Success = pass complete / shot scored (and on target) / dribble complete / duel won / save made / claim held.
# Run: python3 -I game/scripts/benchmarks_statsbomb_techniques.py ~/football-data/statsbomb/pl1516 out.json
import collections, json, math, os, sys

def nm(d, k):
    v = (d or {}).get(k)
    return v.get('name') if isinstance(v, dict) else None

def length(e):
    a, b = e.get('location'), (e.get('pass') or {}).get('end_location')
    return math.hypot(b[0] - a[0], b[1] - a[1]) * 0.9144 if a and b else 0   # yards → m

def goal_dist(e):
    x, y = e.get('location', [0, 40])
    return math.hypot(120 - x, 40 - y) * 0.9144

# technique code → (test on the event, success test). Each event can count for several techniques (a headed cross).
# 11/30: an aerial duel is TWO events — the loser's 'Duel: Aerial Lost' and the winner's next action (pass / shot / clearance /
# miscontrol) flagged aerial_won. R1 counted the losses only (so no rating); both now, so each man's aerial duels won / fought.
def techniques(e):
    won = any((e.get(k) or {}).get('aerial_won') for k in ('pass', 'shot', 'clearance', 'miscontrol'))
    return ([('def-aerial-duel', True)] if won else []) + techniques_of(e)

def techniques_of(e):
    t = e['type']['name']; out = []
    if t == 'Pass':
        p = e['pass']; ok = not p.get('outcome'); h, bp = nm(p, 'height'), nm(p, 'body_part'); L = length(e)
        foot = bp in ('Right Foot', 'Left Foot'); restart = nm(p, 'type') in ('Throw-in', 'Free Kick', 'Goal Kick', 'Corner', 'Kick Off')
        if not restart and not p.get('cross'):
            if foot and h == 'Ground Pass' and L < 15: out.append('pass-push-short')
            if foot and h in ('Ground Pass', 'Low Pass') and 15 <= L < 30: out.append('pass-driven-medium')
            if foot and h in ('Ground Pass', 'Low Pass') and L >= 30: out.append('pass-driven-long')
            if foot and h == 'High Pass' and L >= 30: out.append('pass-lofted-long')
            if foot and h == 'High Pass' and L < 25: out.append('pass-chip')
            if bp == 'Head': out.append('pass-header')
        if p.get('through_ball') or nm(p, 'technique') == 'Through Ball': out.append('pass-through')
        if p.get('switch'): out.append('pass-switch')
        if p.get('cross'):
            tech = nm(p, 'technique')
            if tech == 'Inswinging': out.append('cross-inswinging')
            if tech == 'Outswinging': out.append('cross-outswinging')
            if h in ('Ground Pass', 'Low Pass'): out.append('cross-driven-low')
            if h == 'High Pass': out.append('cross-lofted-far-post' if (p.get('end_location') or [0, 40])[1] and abs((p.get('end_location') or [0, 40])[1] - 40) > 4 else 'cross-driven-high')
        if p.get('cut_back'): out.append('cross-cutback')
        if bp == 'Keeper Arm': out.append('gk-throw')
        if bp == 'Drop Kick': out.append('gk-drop-kick')
        if nm(p, 'type') == 'Goal Kick': out.append('restart-goal-kick')
        if nm(p, 'type') == 'Throw-in': out.append('restart-throw-in')
        if nm(p, 'type') == 'Corner': out.append('restart-corner')
        return [(c, ok) for c in out]
    if t == 'Shot':
        s = e['shot']; goal = nm(s, 'outcome') == 'Goal'; tech, bp = nm(s, 'technique'), nm(s, 'body_part')
        m = {'Half Volley': 'shot-half-volley', 'Volley': 'shot-volley', 'Overhead Kick': 'shot-bicycle', 'Lob': 'shot-chip',
             'Diving Header': 'header-diving', 'Backheel': 'shot-backheel'}
        if tech in m: out.append(m[tech])
        if bp == 'Head': out.append('header-attacking')
        if s.get('first_time'): out.append('shot-first-time')
        if nm(s, 'type') == 'Open Play' and bp in ('Right Foot', 'Left Foot'):
            out.append('shot-long-range' if goal_dist(e) > 22 else 'shot-placed')
        if nm(s, 'type') == 'Penalty': out.append('restart-penalty')
        if nm(s, 'type') == 'Free Kick': out.append('restart-direct-free-kick')
        return [(c, goal) for c in out]
    if t == 'Dribble':
        d = e.get('dribble') or {}; ok = nm(d, 'outcome') == 'Complete'
        out = [('dribble-take-on', ok)]
        if d.get('nutmeg'): out.append(('dribble-nutmeg', ok))
        return out
    if t == 'Duel':
        d = e.get('duel') or {}; k = nm(d, 'type'); o = nm(d, 'outcome') or ''
        if k == 'Tackle': return [('def-tackle', o in ('Won', 'Success', 'Success In Play', 'Success Out'))]
        if k == 'Aerial Lost': return [('def-aerial-duel', False)]
    if t == 'Clearance':
        c = e.get('clearance') or {}; bp = nm(c, 'body_part') or ('Head' if c.get('head') else None)
        if bp == 'Head': return [('def-header-clear', True)]
        if bp in ('Right Foot', 'Left Foot'): return [('def-clear-foot', True)]
    if t == 'Interception':
        return [('def-intercept', (nm(e.get('interception'), 'outcome') or '') in ('Won', 'Success', 'Success In Play', 'Success Out'))]
    if t == 'Block':
        return [('def-block', True)]
    if t == 'Miscontrol':
        return [('recv-control', False)]
    if t == 'Ball Receipt*':
        return [('recv-control', not (e.get('ball_receipt') or {}).get('outcome'))]
    if t == 'Goal Keeper':
        g = e['goalkeeper']; k, tech = nm(g, 'type'), nm(g, 'technique'); o = nm(g, 'outcome') or ''
        if k in ('Shot Saved', 'Goal Conceded', 'Saved To Post', 'Shot Saved Off T', 'Shot Saved To Post'):
            saved = k != 'Goal Conceded'
            return [('gk-dive-save' if tech == 'Diving' else 'gk-set-save', saved)]
        if k == 'Collected': return [('gk-claim-cross', 'Fail' not in o)]
        if k == 'Punch': return [('gk-punch', 'Fail' not in o)]
        if k == 'Keeper Sweeper': return [('gk-sweeper', 'Fail' not in o and 'Lost' not in o)]
    return []

def main():
    D, out_path = sys.argv[1], sys.argv[2]
    ms = json.load(open(os.path.join(D, 'matches_2_27.json')))
    lg_n, lg_ok = collections.Counter(), collections.Counter()
    pl_n, pl_ok = collections.Counter(), collections.Counter()
    names = {}
    for m in ms:
        for e in json.load(open(os.path.join(D, f"{m['match_id']}.json"))):
            if 'player' not in e: continue
            pid = e['player']['id']; names[pid] = (e['player']['name'], e['team']['name'])
            for code, ok in techniques(e):
                lg_n[code] += 1; lg_ok[code] += ok
                pl_n[(pid, code)] += 1; pl_ok[(pid, code)] += ok
    tm = 2 * len(ms)
    league = {c: dict(per_team_match=round(n / tm, 2), success_pct=round(100 * lg_ok[c] / n, 1), n=n) for c, n in lg_n.most_common()}
    players = collections.defaultdict(dict)
    for (pid, c), n in pl_n.items():
        players[str(pid)][c] = [n, pl_ok[(pid, c)]]
    json.dump(dict(league=league, players=players, names={str(k): v for k, v in names.items()}, matches=len(ms)), open(out_path, 'w'))
    print(f"{len(league)} techniques measured, {len(players)} players, {len(ms)} matches")
    for c, v in league.items():
        print(f"  {c:28s} {v['per_team_match']:7.2f} a team-match   {v['success_pct']:5.1f}% off")

if __name__ == '__main__':
    main()
