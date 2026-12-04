#!/usr/bin/env python3
"""scripts/taxonomy/check_machine_sync.py — the engine's machines/states and the database agree.

The sibling check_engine_sync.py holds the generated taxonomy header (FH_BEHAVIOUR codes) against
game_engine_behaviours. Machines and their states were never brought under that
contract, so game_machines / game_machine_states drifted from the engine unchecked.

This reports the gap both ways. REPORT ONLY for now (always exit 0) so it cannot
block `make game-deploy` while the backlog is still being worked through; flip
STRICT to True once the two sides agree.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
HPP = os.path.join(ROOT, 'game/src/ai/concepts/Machines.hpp')
STRICT = True


def strip_comments(src):
    src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
    return re.sub(r'//[^\n]*', '', src)


def engine_side():
    with open(HPP, encoding='utf-8') as f:
        src = strip_comments(f.read())
    m = re.search(r'enum\s+class\s+MachineId[^{]*\{(.*?)\}', src, re.S)
    machines = []
    if m:
        for part in m.group(1).split(','):
            name = part.split('=')[0].strip()
            if name:
                machines.append(name)
    states = {}
    for ns, body in re.findall(r'namespace\s+(\w+)\s*\{\s*enum[^{]*\{(.*?)\}', src, re.S):
        vals = [p.split('=')[0].strip() for p in body.split(',')]
        states[ns] = [v for v in vals if v]
    return machines, states


def psql(sql):
    r = subprocess.run(['sudo', '-n', 'podman', 'exec', '-i', 'footballhome_db', 'psql',
                        '-U', 'footballhome_user', '-d', 'footballhome', '-At', '-F', '|', '-c', sql],
                       capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if r.returncode != 0:
        sys.stderr.write('check_machine_sync: could not read the database: ' + r.stderr.strip() + '\n')
        sys.exit(2)
    return [ln.split('|') for ln in r.stdout.splitlines() if ln.strip()]


def main():
    machines, states = engine_side()
    with open(HPP, encoding='utf-8') as f:
        ids = {int(n): name for name, n in re.findall(r'(\w+)\s*=\s*(\d+)', re.search(r'enum\s+class\s+MachineId[^{]*\{(.*?)\}', strip_comments(f.read()), re.S).group(1))}
    # the generated machines (Machines.gen.hpp, from gen_machines.py) — same numbering, 17+
    gen_path = os.path.join(ROOT, 'game/src/ai/concepts/Machines.gen.hpp')
    if os.path.exists(gen_path):
        with open(gen_path, encoding='utf-8') as f:
            gsrc = strip_comments(f.read())
        for name, num in re.findall(r'inline constexpr int (\w+) = (\d+);', gsrc):
            if not name.startswith('k'):
                ids[int(num)] = name
                machines.append(name)
        for ns, body in re.findall(r'namespace (\w+) \{ inline constexpr std::uint8_t ([^;]*);', gsrc):
            states[ns] = [p.split('=')[0].strip() for p in body.split(',')]
    print(f'engine: {len(machines)} MachineId values, {len(states)} state namespaces, '
          f'{sum(len(v) for v in states.values())} state enum values')

    rows = psql("SELECT code, coalesce(engine_code,''), coalesce(moment,'(none)') FROM game_machines ORDER BY code")
    srows = psql("""SELECT m.code, s.code, coalesce(s.engine_code,'')
                    FROM game_machines m JOIN game_machine_states s ON s.machine_id = m.id
                    ORDER BY m.code, s.sort_order""")
    terms = psql("SELECT kind, code, coalesce(wire_index::text,'') FROM game_engine_terms WHERE kind IN ('machine','machine_state')")
    t_machine = {c: w for k, c, w in terms if k == 'machine'}
    t_state = {c for k, c, _ in terms if k == 'machine_state'}
    print(f'database: {len(rows)} machines, {len(srows)} states · engine names: {len(t_machine)} machines, {len(t_state)} machine states')

    # ── engine ⇄ engine names: every MachineId number has a machine name row with that wire, and back ──
    wires = {int(w) for w in t_machine.values() if w}
    no_name = sorted(n for n in ids if n not in wires)
    no_id = sorted(w for w in wires if w not in ids)
    print(f'\nMachineId with no engine-name row (by number): {len(no_name)}' + ''.join(f'\n  {n} {ids[n]}' for n in no_name))
    print(f'engine-name machines whose number is not a MachineId: {len(no_id)}' + ''.join(f'\n  {w}' for w in no_id))

    unwired_m = [r for r in rows if not r[1]]
    unwired_s = [r for r in srows if not r[2]]
    print(f'\nmachines with no engine_code: {len(unwired_m)}')
    for code, _, moment in unwired_m:
        print(f'  {moment:<18} {code}')
    print(f'\nstates with no engine_code: {len(unwired_s)}')
    byphase = {}
    for mcode, scode, _ in unwired_s:
        byphase[mcode] = byphase.get(mcode, 0) + 1
    for mcode in sorted(byphase):
        print(f'  {byphase[mcode]:>3}  {mcode}')

    # ── THE convention (plan §10.1, settled 2026-11-28): a machine's engine_code is an engine machine name;
    # a state's engine_code is <that machine engine_code>.<leaf> and is an engine machine-state name
    # ('asleep', every machine's state 0, needs no row of its own). ──
    bym = {r[0]: r[1] for r in rows}
    bad_m = [(c, e) for c, e, _ in rows if e and e not in t_machine]
    bad_s = []
    for mcode, scode, secode in srows:
        if not secode:
            continue
        me = bym.get(mcode, '')
        ok = me in t_machine and secode.startswith(me + '.') and (secode in t_state or secode == me + '.asleep')
        if not ok:
            bad_s.append((mcode, scode, secode))
    print(f'\nmachines whose engine_code is not an engine machine name: {len(bad_m)}')
    for c, e in bad_m:
        print(f'  {c}: {e!r}')
    print(f'states whose engine_code breaks <machine>.<state> (an engine machine-state name): {len(bad_s)}')
    for mcode, scode, got in bad_s[:40]:
        print(f'  {mcode}/{scode}: {got!r}')

    # ── back the other way: engine names nothing on the page points at ──
    used_m = {e for _, e, _ in rows if e}
    used_s = {e for _, _, e in srows if e}
    orphan_m = sorted(c for c in t_machine if c not in used_m)
    orphan_s = sorted(c for c in t_state if c not in used_s)
    print(f'\nengine machines with no page row: {len(orphan_m)}' + ''.join(f'\n  {c}' for c in orphan_m))
    print(f'engine machine-states with no page row: {len(orphan_s)}' + ''.join(f'\n  {c}' for c in orphan_s))

    # ── every state is IN THE C++ (owner 11/28: "is the c++ in there too for all etc?"): its leaf is a value of the
    # engine's own enum for that machine — the MachineId state namespaces (Machines.hpp + Machines.gen.hpp) and, for the
    # layers sent on their own frames, ai::Phase, ai::Why, concepts::Eyes / MarkStep and the job states.
    def camel(x):
        return ''.join(p.capitalize() for p in re.split(r'[^a-zA-Z0-9]+', x) if p)
    def enum_vals(path, name):
        with open(os.path.join(ROOT, path), encoding='utf-8') as f:
            m = re.search(r'enum\s+class\s+' + name + r'\b[^{]*\{(.*?)\}', strip_comments(f.read()), re.S)
        return {v.split('=')[0].strip() for v in m.group(1).split(',') if v.strip()} if m else set()
    NS = {'marking_scheme': 'marking', 'cover_shadow': 'shadow', 'pressing_distance': 'pdist', 'loose_ball': 'looseball',
          'double_team': 'doubleteam', 'possession_read': 'possread', 'press_way': 'pressway', 'press_arrival': 'arrival',
          'just_lost': 'lost', 'just_lost_ways': 'lostways', 'just_won': 'won'}
    ALIAS = {'double_team.second': 'SecondMan', 'keeper.punt': 'KeeperPunt', 'keeper.position': 'KeeperPosition',
             'keeper.dive': 'KeeperDive', 'on_ball.restart': 'TakeRestart', 'on_ball.corner': 'CornerKick'}
    LAYER = {'phase': enum_vals('game/src/ai/TeamPhase.hpp', 'Phase'), 'on_ball': enum_vals('game/src/ai/Orders.hpp', 'Why'),
             'keeper': enum_vals('game/src/ai/Orders.hpp', 'Why'), 'eyes': enum_vals('game/src/ai/concepts/Marking.hpp', 'Eyes'),
             'mark_step': enum_vals('game/src/ai/concepts/Marking.hpp', 'MarkStep')}
    job_states = {r[0] for r in psql("SELECT code FROM game_engine_terms WHERE kind = 'state'")}
    not_in_cpp = []
    for mcode, scode, secode in srows:
        if not secode or '.' not in secode:
            continue
        mec, leaf = secode.split('.', 1)
        if leaf == 'asleep':
            continue
        want = ALIAS.get(secode, camel(leaf))
        if mec == 'job':
            ok = leaf in job_states
        elif mec in LAYER:
            ok = want in LAYER[mec]
        else:
            ok = want in states.get(NS.get(mec, mec), [])
        if not ok:
            not_in_cpp.append((mcode, scode, secode))
    print(f'\nstates NOT in the C++ enums: {len(not_in_cpp)}')
    for row in not_in_cpp:
        print(f'  {row[0]}/{row[1]}: {row[2]!r}')

    refs = [r for r in srows if re.fullmatch(r'c\d+', r[1])]
    print(f'\nstates still coded as catalogue concepts (cNNN): {len(refs)} '
          f'({sum(1 for r in refs if r[2])} of them already carry a real engine name in engine_code)')

    ok = not (no_name or no_id or unwired_m or unwired_s or bad_m or bad_s or orphan_m or orphan_s or not_in_cpp)
    print('\ncheck_machine_sync: ' + ('OK' if ok else 'OUT OF SYNC (report only)'))
    return 1 if (STRICT and not ok) else 0


if __name__ == '__main__':
    sys.exit(main())
