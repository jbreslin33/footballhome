#!/usr/bin/env python3
# game/scripts/benchmarks_team_manager_profiles.py — every Premier League 2015/16 team's DEFENDING profile per manager
# spell (StatsBomb Open Data: the manager is on each match). The real target each team's plan is fitted to, and the
# season's coach changes = natural experiments for the coach-model VS test (docs/game-brains.md §5.3b).
# Run: python3 -I game/scripts/benchmarks_team_manager_profiles.py ~/football-data/statsbomb/pl1516 [out.json]
import json, os, sys, collections
D = sys.argv[1]
ms = json.load(open(os.path.join(D, 'matches_2_27.json')))
spell = collections.defaultdict(list)   # (team, manager) -> per-match rows
for m in sorted(ms, key=lambda m: m['match_date']):
    ev = json.load(open(os.path.join(D, f"{m['match_id']}.json")))
    for side, other in (('home_team', 'away_team'), ('away_team', 'home_team')):
        team = m[side][side + '_name']
        mgr = (m[side].get('managers') or [{}])[0]
        mname = mgr.get('nickname') or mgr.get('name') or '?'
        us = lambda e: e.get('team', {}).get('name') == team
        pres = [e for e in ev if us(e) and e['type']['name'] == 'Pressure']
        high = sum(1 for e in pres if e.get('location', [0])[0] >= 80)
        cp = sum(1 for e in pres if e.get('counterpress'))
        opp_passes = sum(1 for e in ev if not us(e) and e['type']['name'] == 'Pass' and e.get('location', [999])[0] <= 72)
        act = sum(1 for e in ev if us(e) and e.get('location', [0])[0] >= 48 and (e['type']['name'] in ('Interception', 'Foul Committed')
                  or (e['type']['name'] == 'Duel' and e.get('duel', {}).get('type', {}).get('name') == 'Tackle')))
        pu = sum(1 for e in ev if us(e) and e['type']['name'] == 'Pass'); po = sum(1 for e in ev if not us(e) and e['type']['name'] == 'Pass')
        spell[(team, mname)].append(dict(date=m['match_date'], pres=len(pres), high=high, cp=cp, opp_passes=opp_passes, act=act, pu=pu, po=po))
out = []
for (team, mgr), rs in spell.items():
    n = len(rs); s = lambda k: sum(r[k] for r in rs)
    out.append(dict(team=team, manager=mgr, matches=n, first=min(r['date'] for r in rs), last=max(r['date'] for r in rs),
                    pressures=s('pres') / n, their_third=s('high') / n, share_their_third=100 * s('high') / max(1, s('pres')),
                    counterpress_pct=100 * s('cp') / max(1, s('pres')), ppda=s('opp_passes') / max(1, s('act')),
                    possession=100 * s('pu') / max(1, s('pu') + s('po'))))
out.sort(key=lambda r: (r['team'], r['first']))
print(f"{'team':24s} {'manager':22s} {'n':>3s} {'press':>6s} {'3rd':>5s} {'share':>6s} {'cp%':>5s} {'PPDA':>5s} {'poss':>5s}")
for r in out:
    print(f"{r['team']:24s} {r['manager'][:22]:22s} {r['matches']:3d} {r['pressures']:6.1f} {r['their_third']:5.1f} {r['share_their_third']:6.1f} {r['counterpress_pct']:5.1f} {r['ppda']:5.1f} {r['possession']:5.1f}")
teams = collections.Counter(r['team'] for r in out)
print('\nmanager changes:', ', '.join(f"{t}: " + ' → '.join(f"{r['manager']} ({r['matches']})" for r in out if r['team'] == t) for t, c in teams.items() if c > 1))
if len(sys.argv) > 2: json.dump(out, open(sys.argv[2], 'w'), indent=1)
