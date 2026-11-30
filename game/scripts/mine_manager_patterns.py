#!/usr/bin/env python3
# game/scripts/mine_manager_patterns.py — DEFENDING patterns per manager from Premier League 2015/16 events
# (StatsBomb Open Data), the way the coaching books find a pattern: the same situation → the same response, 10+ times,
# clearly more often than the league does (owner 11/29: "like the books that look for trends when something happens 10
# or more times" · "for each manager" · "and for the players brains").
#
# SITUATION — their man receives the ball: his position group, where (thirds and channels from HIS side), the moment
# (just won it: within 5 s of their possession starting / settled), under pressure or not.
# RESPONSE — this manager's side in the next 3 s: the first press / tackle / interception / foul / block and which of
# OUR position groups did it, or nobody.
# OUTCOME — won back within 5 s of the receipt.
# A PATTERN: count ≥ MIN and its rate in that situation ≥ LIFT × the league's rate (for "nobody": ≥ NONE_LIFT).
# TWO-SIDED (11/30, after mig 5137: one-sided pieces pushed West Brom to press HIGHER): also what the side did LESS than
# the league — a press by one of our position groups the league makes in that situation ≥ MIN times at THIS side's
# volume (league rate × the side's spells) but this side made at ≤ league ÷ LIFT ("direction": "less"). A deep side's
# identity is mostly what it does not do.
# Limits: events show only men near the ball — the off-ball shape is not here (no 360 for this season).
# Run: python3 -I game/scripts/mine_manager_patterns.py ~/football-data/statsbomb/pl1516 out.json
import collections, json, os, sys

MIN, LIFT, NONE_LIFT = 10, 1.5, 1.25
GROUP = {
    'Goalkeeper': 'GK',
    'Right Center Back': 'CB', 'Left Center Back': 'CB', 'Center Back': 'CB',
    'Right Back': 'FB', 'Left Back': 'FB', 'Right Wing Back': 'FB', 'Left Wing Back': 'FB',
    'Right Defensive Midfield': 'DM', 'Left Defensive Midfield': 'DM', 'Center Defensive Midfield': 'DM',
    'Right Center Midfield': 'CM', 'Left Center Midfield': 'CM', 'Center Midfield': 'CM',
    'Right Midfield': 'WM', 'Left Midfield': 'WM', 'Right Wing': 'W', 'Left Wing': 'W',
    'Right Attacking Midfield': 'AM', 'Left Attacking Midfield': 'AM', 'Center Attacking Midfield': 'AM',
    'Right Center Forward': 'FW', 'Left Center Forward': 'FW', 'Center Forward': 'FW', 'Secondary Striker': 'FW',
}
NAME = {'GK': 'keeper', 'CB': 'centre-back', 'FB': 'full-back', 'DM': 'holding midfielder', 'CM': 'central midfielder',
        'WM': 'wide midfielder', 'W': 'winger', 'AM': 'attacking midfielder', 'FW': 'centre-forward'}
ACT = {'Pressure': 'presses', 'Interception': 'intercepts', 'Foul Committed': 'fouls', 'Block': 'blocks'}

def t(e):
    h, m, s = e['timestamp'].split(':')
    return e['period'] * 10000 + int(h) * 3600 + int(m) * 60 + float(s)

def main():
    D, out_path = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None
    ms = json.load(open(os.path.join(D, 'matches_2_27.json')))
    sit_n = collections.Counter()                      # (mgr, sit)
    resp_n = collections.Counter(); resp_won = collections.Counter()   # (mgr, sit, resp)
    lg_sit = collections.Counter(); lg_resp = collections.Counter()
    for m in ms:
        ev = json.load(open(os.path.join(D, f"{m['match_id']}.json")))
        mgr_of = {}
        for side in ('home_team', 'away_team'):
            mg = (m[side].get('managers') or [{}])[0]
            mgr_of[m[side][side + '_name']] = f"{mg.get('nickname') or mg.get('name') or '?'} — {m[side][side + '_name']}"
        poss_start = {}
        for e in ev:
            poss_start.setdefault(e['possession'], t(e))
        times = [t(e) for e in ev]
        for i, e in enumerate(ev):
            if e['type']['name'] != 'Ball Receipt*' or 'location' not in e or e.get('ball_receipt', {}).get('outcome'):
                continue
            them = e['team']['name']
            us = next((k for k in mgr_of if k != them), None)
            if us is None: continue
            pg = GROUP.get(e.get('position', {}).get('name', ''), None)
            if not pg: continue
            x, y = e['location']
            zone = 'their third' if x < 40 else 'middle third' if x < 80 else 'our third'
            lane = 'wide' if (y < 18 or y > 62) else 'central'
            moment = 'just won' if t(e) - poss_start.get(e['possession'], t(e)) <= 5 else 'settled'
            sit = (pg, zone, lane, moment)
            t0 = times[i]
            resp, won = ('nobody',), False
            for j in range(i + 1, len(ev)):
                f = ev[j]
                if times[j] - t0 > 5: break
                if f.get('possession_team', {}).get('name') == us and times[j] - t0 <= 5: won = True
                if resp == ('nobody',) and times[j] - t0 <= 3 and f.get('team', {}).get('name') == us:
                    k = f['type']['name']
                    if k == 'Duel' and f.get('duel', {}).get('type', {}).get('name') == 'Tackle': k = 'Tackle'
                    if k in ACT or k == 'Tackle':
                        g = GROUP.get(f.get('position', {}).get('name', ''), '?')
                        resp = (k, g)
            mk = mgr_of[us]
            sit_n[(mk, sit)] += 1; lg_sit[sit] += 1
            resp_n[(mk, sit, resp)] += 1; lg_resp[(sit, resp)] += 1
            if won: resp_won[(mk, sit, resp)] += 1
    patterns = collections.defaultdict(list)
    for (mk, sit, resp), n in resp_n.items():
        if n < MIN: continue
        rate = n / sit_n[(mk, sit)]
        lg = lg_resp[(sit, resp)] / max(1, lg_sit[sit])
        lift = rate / lg if lg > 0 else 99
        if lift < (NONE_LIFT if resp == ('nobody',) else LIFT): continue
        pg, zone, lane, moment = sit
        who = 'nobody goes' if resp == ('nobody',) else f"our {NAME.get(resp[1], resp[1])} {ACT.get(resp[0], 'tackles')}"
        text = f"Their {NAME[pg]} gets it in {zone}, {lane}, {moment} → {who} within 3 s"
        patterns[mk].append(dict(text=text, situation=dict(their=pg, zone=zone, lane=lane, moment=moment),
                                 response=list(resp), count=n, rate=round(100 * rate, 1), league_rate=round(100 * lg, 1),
                                 lift=round(lift, 2), won_back_pct=round(100 * resp_won[(mk, sit, resp)] / n, 1)))
    # the LESS side: presses only (the engine's presser), by the ENGINE's position groups — holding + central midfielder
    # = one, winger + wide midfielder = one (game_engine_role_code). On the fine groups a side that played wingers came
    # out "less" on wide midfielders and cancelled its own winger GO piece (Spurs, 11/30 harness).
    EG = {'DM': 'CM', 'WM': 'W'}
    EN = {'CM': 'central midfielder (6 or 8)', 'W': 'wide man (winger or wide midfielder)'}
    m_resp, m_lg, m_won = collections.Counter(), collections.Counter(), collections.Counter()
    for (mk, sit, resp), n in resp_n.items():
        if resp[0] == 'Pressure': m_resp[(mk, sit, EG.get(resp[1], resp[1]))] += n; m_won[(mk, sit, EG.get(resp[1], resp[1]))] += resp_won[(mk, sit, resp)]
    for (sit, resp), n in lg_resp.items():
        if resp[0] == 'Pressure': m_lg[(sit, EG.get(resp[1], resp[1]))] += n
    groups = sorted({EG.get(g, g) for g in NAME} - {'GK'})
    for (mk, sit), sn in sit_n.items():
        for g in groups:
            resp = ('Pressure', g)
            lg = m_lg[(sit, g)] / max(1, lg_sit[sit])
            if lg * sn < MIN: continue
            n = m_resp.get((mk, sit, g), 0)
            rate = n / sn
            if rate > lg / LIFT: continue
            pg, zone, lane, moment = sit
            text = f"Their {NAME[pg]} gets it in {zone}, {lane}, {moment} → our {EN.get(g, NAME[g])} presses less than the league within 3 s"
            patterns[mk].append(dict(text=text, situation=dict(their=pg, zone=zone, lane=lane, moment=moment),
                                     response=list(resp), direction='less', count=n, expected=round(lg * sn, 1),
                                     rate=round(100 * rate, 1), league_rate=round(100 * lg, 1),
                                     lift=round(rate / lg, 2), won_back_pct=round(100 * m_won[(mk, sit, g)] / n, 1) if n else 0.0))
    for mk in patterns: patterns[mk].sort(key=lambda p: (p.get('direction') == 'less', -(p.get('expected', p['count']) * (p['lift'] if p.get('direction') != 'less' else 1 / max(0.05, p['lift'])))))
    total = sum(len(v) for v in patterns.values())
    less = sum(1 for v in patterns.values() for p in v if p.get('direction') == 'less')
    print(f"{total} patterns across {len(patterns)} manager spells (≥{MIN} times, lift ≥{LIFT}; nobody ≥{NONE_LIFT}; {less} LESS: expected ≥{MIN}, ≤ league ÷ {LIFT})\n")
    for mk in sorted(patterns, key=lambda k: -len(patterns[k])):
        ps = patterns[mk]
        print(f"{mk}: {len(ps)} patterns")
        for p in ps[:4]:
            print(f"   {p['text']}: {p['count']}× ({p['rate']}% v league {p['league_rate']}%), won back {p['won_back_pct']}%")
    if out_path: json.dump(patterns, open(out_path, 'w'), indent=1)

if __name__ == '__main__':
    main()
