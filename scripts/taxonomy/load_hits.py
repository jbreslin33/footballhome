#!/usr/bin/env python3
"""scripts/taxonomy/load_hits.py — a harness run's behaviour counts into the database, as a migration.

fh-game-match with GAME_HITS_OUT=<file> writes how often each FH_BEHAVIOUR marker ran (game/src/taxonomy/Behaviour.hpp).
This writes database/migrations/<N>-behaviour-hits-<date>.sql: one game_engine_behaviour_runs row and its hits
(mig 5344), so the taxonomy map's "fires" column reads the latest real 90. With --apply it also runs it.

  POSTGRES_DB=fh_game_scratch GAME_HITS_OUT=/tmp/hits.json game/scripts/match.sh 2 90
  python3 scripts/taxonomy/load_hits.py /tmp/hits.json --migration 5345 [--apply] [--note "..."]

Codes the database does not have (a stale binary) are refused, so a run can never name a behaviour that is not a row.
"""
import argparse, datetime, json, os, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))


def psql(sql, stdin=None):
    r = subprocess.run(['sudo', '-n', 'podman', 'exec', '-i', 'footballhome_db', 'psql', '-U', 'footballhome_user',
                        '-d', 'footballhome', '-At', '-v', 'ON_ERROR_STOP=1'] + (['-c', sql] if sql else []),
                       input=stdin, capture_output=True, text=True, stdin=None if stdin is not None else subprocess.DEVNULL)
    if r.returncode:
        sys.exit('load_hits: ' + r.stderr.strip())
    return r.stdout


def q(s):
    return "'" + s.replace("'", "''") + "'"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('hits')
    ap.add_argument('--migration', type=int, required=True)
    ap.add_argument('--apply', action='store_true')
    ap.add_argument('--note', default='')
    ap.add_argument('--source-db', default=os.environ.get('POSTGRES_DB', 'fh_game_scratch'))
    a = ap.parse_args()

    d = json.load(open(a.hits))
    hits = d['hits']
    rows = set(psql('SELECT code FROM game_engine_behaviours').split())
    unknown = sorted(set(hits) - rows)
    if unknown:
        sys.exit('load_hits: codes with no game_engine_behaviours row (rebuild the binary from a fresh header): ' + ', '.join(unknown))
    rev = subprocess.run(['git', '-C', ROOT, 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True).stdout.strip()
    stamp = datetime.datetime.fromtimestamp(os.path.getmtime(a.hits)).astimezone()
    teams = ' v '.join(x for x in (os.environ.get('GAME_TEAM_HOME', ''), os.environ.get('GAME_TEAM_AWAY', '')) if x)
    fired = sum(1 for v in hits.values() if v > 0)
    name = f'{a.migration}-behaviour-hits-{stamp:%Y%m%d}.sql'
    path = os.path.join(ROOT, 'database/migrations', name)
    if os.path.exists(path):
        sys.exit('load_hits: ' + name + ' exists')
    L = [f'-- {a.migration}: behaviour hits from a harness run (scripts/taxonomy/load_hits.py, mig 5344) — '
         f'{d["matches"]} match(es), {d["ticks"]} ticks, {fired} of {len(hits)} behaviours fired. Generated; do not edit.',
         'BEGIN;',
         'WITH r AS (INSERT INTO game_engine_behaviour_runs (run_at, source_db, matches, ticks, teams, git_rev, note) VALUES '
         f'({q(stamp.isoformat())}, {q(a.source_db)}, {int(d["matches"])}, {int(d["ticks"])}, {q(teams)}, {q(rev)}, {q(a.note)}) RETURNING id)',
         'INSERT INTO game_engine_behaviour_hits (run_id, code, hits) SELECT r.id, v.code, v.hits FROM r, (VALUES']
    L.append(',\n'.join(f'  ({q(k)}, {int(v)})' for k, v in sorted(hits.items())))
    L.append(') AS v(code, hits);')
    L.append(f"INSERT INTO schema_migrations (filename) VALUES ({q(name)}) ON CONFLICT DO NOTHING;")
    L.append('COMMIT;')
    with open(path, 'w') as f:
        f.write('\n'.join(L) + '\n')
    print(f'load_hits: wrote database/migrations/{name} ({fired} of {len(hits)} fired)')
    if a.apply:
        psql(None, stdin=open(path).read())
        print('load_hits: applied')
    return 0


if __name__ == '__main__':
    sys.exit(main())
