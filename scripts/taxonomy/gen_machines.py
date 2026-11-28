#!/usr/bin/env python3
"""scripts/taxonomy/gen_machines.py — the engine's generated machines FROM the database (plan §6 step 3).

Every machine on the 🔀 State machines tab that is not one of the hand-written MachineIds 1–16 gets a number
(kept once given: game_engine_terms kind 'machine' wire_index) and every state an enum value (its order on the
page). Writes
  game/src/ai/concepts/Machines.gen.hpp   the C++ (namespace concepts::gen) — never edit by hand
  database/migrations/<N>-machines-gen-<stamp>.sql   (with --migration N) the naming rows that match it
so DB ⇄ C++ are in sync by construction: rename on the page, regenerate, and the compiler names every rule
that no longer fits. Run:  python3 scripts/taxonomy/gen_machines.py --migration 5048
"""
import os, re, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
HPP = os.path.join(ROOT, 'game/src/ai/concepts/Machines.gen.hpp')
FIRST = 17


def psql(sql):
    r = subprocess.run(['sudo', '-n', 'podman', 'exec', '-i', 'footballhome_db', 'psql', '-U', 'footballhome_user',
                        '-d', 'footballhome', '-At', '-F', '\t', '-c', sql], capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if r.returncode:
        sys.exit('gen_machines: ' + r.stderr.strip())
    return [ln.split('\t') for ln in r.stdout.splitlines() if ln.strip()]


def camel(code):
    return ''.join(p.capitalize() for p in re.split(r'[^a-zA-Z0-9]+', code) if p)


def snake(code):
    return re.sub(r'[^a-z0-9]+', '_', code.lower()).strip('_')


def q(s):
    return "'" + s.replace("'", "''") + "'"


def main():
    mig = None
    if '--migration' in sys.argv:
        mig = int(sys.argv[sys.argv.index('--migration') + 1])
    hand = {r[0] for r in psql("SELECT code FROM game_engine_terms WHERE kind = 'machine' AND wire_index BETWEEN 1 AND 16")}
    wired = {r[0]: int(r[1]) for r in psql("SELECT code, wire_index FROM game_engine_terms WHERE kind = 'machine' AND wire_index >= %d" % FIRST)}
    rows = psql("SELECT id, code, engine_code, title, coalesce(note,'') FROM game_machines WHERE engine_code IS NOT NULL ORDER BY sort_order, id")
    # the generated set: machines whose engine_code is not a hand MachineId and is not a naming-only layer of
    # another frame (job / phase / on-ball / keeper / eyes / marking steps are sent by their own frames)
    other_frames = {'job', 'phase', 'on_ball', 'keeper', 'eyes', 'mark_step', 'shape'} | hand
    gen = [r for r in rows if r[2] not in other_frames and not r[2].startswith('concepts::')]
    nxt = max([FIRST - 1] + list(wired.values())) + 1
    out_sql, machines = [], []
    for mid, mcode, ec, title, note in gen:
        if ec in wired:
            wire = wired[ec]
        else:
            wire, nxt = nxt, nxt + 1
        states = psql(f"SELECT id, code, title, coalesce(engine_code,'') FROM game_machine_states WHERE machine_id = {mid} AND code <> 'asleep' ORDER BY sort_order, id")
        sts = []
        for n, (sid, scode, stitle, sec) in enumerate(states, 1):
            want = f'{ec}.{snake(scode)}'
            if sec != want:
                out_sql.append(f"UPDATE game_machine_states SET engine_code = {q(want)} WHERE id = {sid};")
            sts.append((n, scode, stitle, want))
        machines.append((wire, ec, title, note, sts))
        out_sql.append(f"INSERT INTO game_engine_terms (kind, code, title, note, sort_order, wire_index, parent, definition) VALUES ('machine', {q(ec)}, {q(title)}, 'generated: concepts::gen (Machines.gen.hpp)', {wire}, {wire}, NULL, {q(note[:400])}) "
                       f"ON CONFLICT (kind, code) DO UPDATE SET wire_index = EXCLUDED.wire_index, sort_order = EXCLUDED.sort_order, note = EXCLUDED.note;")
        for n, scode, stitle, want in sts:
            out_sql.append(f"INSERT INTO game_engine_terms (kind, code, title, note, sort_order, wire_index, parent) VALUES ('machine_state', {q(want)}, {q(stitle)}, 'generated: concepts::gen::{ec}::{camel(scode)}', {n}, {n}, {q(ec)}) "
                           f"ON CONFLICT (kind, code) DO UPDATE SET wire_index = EXCLUDED.wire_index, sort_order = EXCLUDED.sort_order, parent = EXCLUDED.parent;")
    # the named-but-unwired states inside hand machines get their engine_code too (they stay ✏️ until a rule exists)
    for mid, sid, scode, ec in psql("""SELECT m.id, s.id, s.code, m.engine_code FROM game_machine_states s JOIN game_machines m ON m.id = s.machine_id
                                       WHERE s.engine_code IS NULL AND m.engine_code IS NOT NULL"""):
        out_sql.append(f"UPDATE game_machine_states SET engine_code = {q(ec + '.' + snake(scode))} WHERE id = {sid};")
        out_sql.append(f"INSERT INTO game_engine_terms (kind, code, title, note, sort_order, wire_index, parent) SELECT 'machine_state', {q(ec + '.' + snake(scode))}, s.title, 'named, no engine rule yet', s.sort_order, NULL, {q(ec)} FROM game_machine_states s WHERE s.id = {sid} ON CONFLICT DO NOTHING;")

    machines.sort()
    last = machines[-1][0] if machines else FIRST - 1
    h = ['// game/src/ai/concepts/Machines.gen.hpp — GENERATED by scripts/taxonomy/gen_machines.py from the 🔀 State',
         '// machines tab (game_machines / game_machine_states). Do not edit: rename on the page and regenerate.',
         '// Numbers are the wire numbers in the MACHINES frame and game_engine_terms.wire_index; a state is its order',
         '// on the page (0 = asleep). The rules that recognise them: ai/concepts/Recognize.cpp.',
         '#pragma once', '', '#include <cstdint>', '', 'namespace fh::game::ai::concepts::gen {', '',
         f'inline constexpr int kFirst = {FIRST};', f'inline constexpr int kLast = {last};',
         f'inline constexpr int kCount = kLast - kFirst + 1;', '',
         '// the machines (wire numbers)']
    h += [f'inline constexpr int {camel(ec)} = {wire};   // {title}' for wire, ec, title, _, _ in machines]
    h += ['']
    for wire, ec, title, _, sts in machines:
        h.append(f'// {wire} {title}')
        h.append(f'namespace {ec} {{ inline constexpr std::uint8_t Asleep = 0, ' + ', '.join(f'{camel(s)} = {n}' for n, s, _, _ in sts) + '; }')
    # the formation lookup (mig 5062): a team's board layout (formations.code, what FormationSpec::code carries) →
    # its top-level family's state in gen::Formation, and — when that family has versions — the version machine + state
    wires = {ec: wire for wire, ec, _, _, _ in machines}
    stnum = {(ec, sc): n for wire, ec, _, _, sts in machines for n, sc, _, _ in sts}
    rows = psql("""SELECT f.code, coalesce(p.code, g.code), g.code, (p.id IS NOT NULL OR EXISTS (SELECT 1 FROM game_formation_families c WHERE c.parent_id = g.id))
                    FROM formations f JOIN game_formation_families g ON g.id = f.family_id
                    LEFT JOIN game_formation_families p ON p.id = g.parent_id ORDER BY f.code""")
    if 'formation' in wires:
        h += ['', '// A team\'s board layout → its formation (gen::Formation state) and version (machine + state; 0 = none).',
              'struct FormationRow { const char* board; std::uint8_t family; int version_machine; std::uint8_t version; };',
              'inline constexpr FormationRow kFormations[] = {']
        for board, top, fam, has in rows:
            fs = stnum.get(('formation', 'f_' + snake(top)), 0)
            vec = 'formation_' + snake(top)
            vm = wires.get(vec, 0) if has == 't' else 0
            vs = stnum.get((vec, 'f_' + snake(fam)), 0) if vm else 0
            h.append(f'    {{"{board}", {fs}, {vm}, {vs}}},')
        h += ['};']
    h += ['', '}  // namespace fh::game::ai::concepts::gen', '']
    open(HPP, 'w').write('\n'.join(h))
    print(f'wrote {os.path.relpath(HPP, ROOT)}: {len(machines)} machines ({FIRST}–{last}), {sum(len(m[4]) for m in machines)} states')
    if mig:
        p = os.path.join(ROOT, f'database/migrations/{mig}-machines-generated.sql')
        open(p, 'w').write(f'-- {mig}: generated by scripts/taxonomy/gen_machines.py — the naming rows matching Machines.gen.hpp.\nBEGIN;\n'
                           + '\n'.join(out_sql) + '\nCOMMIT;\n')
        print('wrote', os.path.relpath(p, ROOT), f'({len(out_sql)} statements)')


if __name__ == '__main__':
    main()
