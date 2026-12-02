#!/usr/bin/env python3
"""benchmarks_keeper_claims.py — who takes THEIR high ball into the box first: the keeper, a defending outfielder, or
an attacker. Real: StatsBomb PL 2015/16 events (a High Pass ending in the box; the first ball event after it — a Goal
Keeper Collected / Punch / Keeper Sweeper / Smother = keeper; a ball out of play = not counted). Sim: fh-game-match's
GAME_GOAL_TRACE (a LOFT kick aimed into the box; the next action within 5 s, before any restart). Also where the ball
lands (real: where it ended; sim: where it was aimed), metres from the goal line (real: yards), and the keeper's
share of each landing band (12/02). FH original.

    python3 -I game/scripts/benchmarks_keeper_claims.py real ~/football-data/statsbomb/pl1516
    python3 -I game/scripts/benchmarks_keeper_claims.py <label> gt1.txt [gt2.txt ...]
"""
import json, sys, glob, collections, os
def real(d):
    C = collections.Counter()
    for f in sorted(glob.glob(os.path.join(d, '*.json'))):
        ev = json.load(open(f))
        if not isinstance(ev, list) or not ev or 'type' not in ev[0]: continue
        for i, e in enumerate(ev):
            if e['type']['name'] != 'Pass': continue
            p = e['pass']
            if p.get('height', {}).get('name') != 'High Pass': continue
            x, y = p['end_location']
            if not (x >= 102 and 18 <= y <= 62): continue
            kind = 'corner' if p.get('type', {}).get('name') == 'Corner' else 'cross' if p.get('cross') else 'other'
            att = e['team']['id']; who = None
            for n in ev[i+1:i+8]:
                t = n['type']['name']
                if t in ('Pressure', 'Carry', 'Ball Receipt*', 'Dispossessed', 'Foul Committed', 'Foul Won', 'Substitution', 'Referee Ball-Drop', 'Camera On', 'Camera off', 'Injury Stoppage', 'Starting XI', 'Tactical Shift') and not (t == 'Ball Receipt*' and n['team']['id'] == att and 'ball_receipt' not in n): continue
                if n['team']['id'] == att:
                    if t in ('Shot', 'Pass', 'Dribble', 'Miscontrol', 'Duel'): who = 'attack'; break
                    continue
                if t == 'Goal Keeper':
                    gt = n['goalkeeper']['type']['name']
                    if gt in ('Collected', 'Punch', 'Keeper Sweeper', 'Smother'): who = 'keeper'; break
                    continue
                if t == 'Pass' and n['pass'].get('type', {}).get('name') in ('Goal Kick', 'Throw-in', 'Corner', 'Free Kick', 'Kick Off'): who = None; break
                if t in ('Clearance', 'Interception', 'Ball Recovery', 'Block', 'Duel', 'Pass', 'Miscontrol'): who = 'outfield'; break
            if who: d = min(int((120 - x) / 3), 5); C[(kind, who)] += 1; C[(kind, 'd', d)] += 1; C[(kind, who, d)] += 1
    return C
def sim(paths):
    C = collections.Counter()
    for pth in paths:
        lines = [l.split() for l in open(pth)]
        for i, f in enumerate(lines):
            if f[0] != 'A' or f[4] != '0' or f[5] != '2': continue
            hx = None
            team = int(f[3]); tx, ty = float(f[10]), float(f[11])
            # team 0 attacks +x
            sg = 1 if team == 0 else -1
            for g in lines[i::-1]:
                if g[0] == 'M': hx = float(g[-2]); break
            if not (tx * sg >= hx - 16.5 and abs(ty) <= 20.16): continue
            kind = 'corner' if f[6] == '4' else 'cross' if f[7] == '3' else 'other'
            t0 = int(f[1]); who = None
            for n in lines[i+1:i+40]:
                if n[0] == 'E': break
                if n[0] != 'A' or int(n[1]) - t0 > 150: continue
                if n[4] in ('0',) and n[2] == f[2]: continue
                if int(n[3]) == team: who = 'attack'; break
                who = 'keeper' if n[18] == '1' else 'outfield'; break
            if who: d = min(int((hx - tx * sg) / 3), 5); C[(kind, who)] += 1; C[(kind, 'd', d)] += 1; C[(kind, who, d)] += 1
    return C
def show(name, C):
    for k in ('corner', 'cross', 'other'):
        n = sum(C[(k, w)] for w in ('keeper', 'outfield', 'attack'))
        if n: print(f"{name:7s} {k:7s} n={n:5d}  keeper {100*C[(k,'keeper')]/n:4.1f}%  outfield {100*C[(k,'outfield')]/n:4.1f}%  attack {100*C[(k,'attack')]/n:4.1f}%   lands 0-3/3-6/6-9/9-12/12-15/15+ m: " + " ".join(f"{100*C[(k,'d',b)]/n:3.0f}" for b in range(6)))
        if n: print(f"{'':7s} {k:7s} keeper's share by where it lands (0-3/3-6/6-9/9-12/12-15/15+): " +
                    " ".join(f"{100*C[(k,'keeper',b)]/C[(k,'d',b)] if C[(k,'d',b)] else 0:3.0f}" for b in range(6)))
if __name__ == '__main__':
    if sys.argv[1] == 'real': show('real', real(sys.argv[2]))
    else: show(sys.argv[1], sim(sys.argv[2:]))
