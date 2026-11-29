#!/usr/bin/env python3
# game/scripts/benchmarks_lfc_coach_change.py — the real target for the coach-model VS test (docs/game-brains.md §5.3b):
# Liverpool 2015/16 under Rodgers (to 4 Oct 2015) v Klopp (from 17 Oct 2015), same squad. StatsBomb Open Data events.
# Run: python3 -I game/scripts/benchmarks_lfc_coach_change.py ~/football-data/statsbomb/pl1516
# 11/29 result: pressures 151 → 178 a match, in their third 28.5 → 33.5, PPDA 14.7 → 12.9, possession 52 → 58 %;
# the shift shows from December (Oct–Nov look like Rodgers). Rodgers n = 8 — a direction, not a precise number.
import json, os, sys, collections
D = sys.argv[1]
matches = [m for m in json.load(open(os.path.join(D, 'matches_2_27.json'))) if 'Liverpool' in (m['home_team']['home_team_name'], m['away_team']['away_team_name'])]
rows = []
for m in sorted(matches, key=lambda m: m['match_date']):
    ev = json.load(open(os.path.join(D, f"{m['match_id']}.json")))
    lfc = lambda e: e.get('team', {}).get('name') == 'Liverpool'
    opp = m['away_team']['away_team_name'] if m['home_team']['home_team_name'] == 'Liverpool' else m['home_team']['home_team_name']
    pres = [e for e in ev if lfc(e) and e['type']['name'] == 'Pressure']
    high = sum(1 for e in pres if e.get('location', [0])[0] >= 80)
    cp = sum(1 for e in pres if e.get('counterpress'))
    # PPDA: their passes in their own 60 % / our defensive actions (tackles, interceptions, fouls) in that zone
    opp_passes = sum(1 for e in ev if not lfc(e) and e['type']['name'] == 'Pass' and e.get('location', [999])[0] <= 72)
    def_act = 0
    for e in ev:
        if not lfc(e) or e.get('location', [0])[0] < 48: continue
        t = e['type']['name']
        if t in ('Interception', 'Foul Committed') or (t == 'Duel' and e.get('duel', {}).get('type', {}).get('name') == 'Tackle'):
            def_act += 1
    wins = [e['location'][0] for e in ev if lfc(e) and e['type']['name'] in ('Ball Recovery', 'Interception') and 'location' in e]
    passes_l = sum(1 for e in ev if lfc(e) and e['type']['name'] == 'Pass')
    passes_o = sum(1 for e in ev if not lfc(e) and e['type']['name'] == 'Pass')
    coach = 'Rodgers' if m['match_date'] < '2015-10-08' else 'Klopp'
    rows.append(dict(date=m['match_date'], opp=opp, coach=coach, pres=len(pres), high=high, high_pct=100 * high / max(1, len(pres)),
                     cp_pct=100 * cp / max(1, len(pres)), ppda=opp_passes / max(1, def_act),
                     win_x=sum(wins) / max(1, len(wins)), poss=100 * passes_l / max(1, passes_l + passes_o)))
def summ(rs):
    k = ['pres', 'high', 'high_pct', 'cp_pct', 'ppda', 'win_x', 'poss']
    return {x: sum(r[x] for r in rs) / len(rs) for x in k}, len(rs)
print('who            n  pressures  in their third  %third  counterpress%  PPDA  win height(x/120)  possession%')
for name, rs in [('Rodgers', [r for r in rows if r['coach'] == 'Rodgers']), ('Klopp', [r for r in rows if r['coach'] == 'Klopp'])]:
    s, n = summ(rs)
    print(f"{name:12s} {n:3d}  {s['pres']:9.1f}  {s['high']:14.1f}  {s['high_pct']:6.1f}  {s['cp_pct']:13.1f}  {s['ppda']:4.1f}  {s['win_x']:17.1f}  {s['poss']:11.1f}")
print('\nKlopp by month (the drift):')
bym = collections.OrderedDict()
for r in rows:
    if r['coach'] == 'Klopp': bym.setdefault(r['date'][:7], []).append(r)
for mo, rs in bym.items():
    s, n = summ(rs)
    print(f"{mo}  n={n}  pressures {s['pres']:6.1f}  in their third {s['high']:5.1f} ({s['high_pct']:4.1f}%)  PPDA {s['ppda']:4.1f}  win height {s['win_x']:5.1f}")
if len(sys.argv) > 2: json.dump(rows, open(sys.argv[2], 'w'), indent=1)
