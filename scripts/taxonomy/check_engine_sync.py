#!/usr/bin/env python3
"""scripts/taxonomy/check_engine_sync.py — the engine's taxonomy and the database agree.

Since 12/03 (game-brains.md §10c slice 1) the engine's behaviours are FH_BEHAVIOUR(<code>) markers whose codes come
from game/src/taxonomy/Taxonomy.gen.hpp, generated from the database (game_engine_behaviours and every coded taxonomy
table) by gen_taxonomy.py. The image build checks the markers against that header (game/scripts/check_behaviours.sh);
this checks the header against the database. `make game-deploy` runs it first and stops on a difference, so the
engine cannot ship with taxonomy names the database no longer has, nor miss rows it has gained.

Exit 0 in sync, 1 out of sync (regenerate: python3 scripts/taxonomy/gen_taxonomy.py, rebuild, commit).
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

if __name__ == '__main__':
    sys.exit(subprocess.call([sys.executable, os.path.join(HERE, 'gen_taxonomy.py'), '--check']))
