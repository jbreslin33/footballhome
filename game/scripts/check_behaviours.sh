#!/usr/bin/env bash
#
# scripts/check_behaviours.sh — every engine behaviour the taxonomy has is marked in the code.
#
# Since 12/03 (game-brains.md §10c slice 1) a behaviour is code, not a comment: FH_BEHAVIOUR(<code>) where it happens
# (src/taxonomy/Behaviour.hpp), and <code> must be a tax::Beh, generated from the game_engine_behaviours rows into
# src/taxonomy/Taxonomy.gen.hpp by scripts/taxonomy/gen_taxonomy.py. A marker with no row does not compile; this
# script catches the other way round — a row (so a generated Beh) that no FH_BEHAVIOUR uses: the behaviour was
# removed (retire its row by migration and regenerate) or its marker was lost. And no old `// [behaviour:]` tags.
#
# Exits 0 (clean) or 1 (violation). Runs in the image build, beside check_no_floats.sh. The header against the
# database is checked on the host, where the DB is: `make game-deploy` runs gen_taxonomy.py --check first.

set -euo pipefail
ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
GEN=src/taxonomy/Taxonomy.gen.hpp
fail=0

rows=$(sed -n '/^enum class Beh /,/^};/p' "$GEN" | grep -oE '^\s+[a-z][a-z0-9_]*,' | tr -d ' ,' | sort -u)
marked=$(grep -RhoE 'FH_BEHAVIOUR\(\s*[a-z0-9_]+\s*\)' --include='*.cpp' --include='*.hpp' src \
           | sed -E 's/FH_BEHAVIOUR\(\s*([a-z0-9_]+)\s*\)/\1/' | grep -vx code | sort -u)

unmarked=$(comm -23 <(printf '%s\n' "$rows") <(printf '%s\n' "$marked"))
if [[ -n "$unmarked" ]]; then
    echo "ERROR: behaviours with a database row but no FH_BEHAVIOUR in src/ (removed? retire the row by migration and" >&2
    echo "       regenerate with scripts/taxonomy/gen_taxonomy.py — or restore the marker):" >&2
    echo "$unmarked" >&2; fail=1
fi

old=$(grep -RnE '//\s*\[behaviour:' --include='*.cpp' --include='*.hpp' src | grep -v '^src/taxonomy/' || true)
if [[ -n "$old" ]]; then
    echo "ERROR: old comment tags — use FH_BEHAVIOUR(<code>) where the behaviour happens:" >&2
    echo "$old" >&2; fail=1
fi

if [[ $fail -eq 0 ]]; then
    echo "check_behaviours.sh: OK ($(printf '%s\n' "$marked" | grep -c .) behaviours marked in the code, all with rows)"
fi
exit $fail
