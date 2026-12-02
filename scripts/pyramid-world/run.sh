#!/bin/sh
# Rebuild every world pyramid (migs 5216/5260/5270): the competitions list, NCAA, then each country's own
# "<X> football league system" article for the deeper levels, then the club lists (clubs.py). Args (--cache DIR) go to
# deepen.py and clubs.py. Rerunnable; public Wikipedia data only.
set -e
cd "$(dirname "$0")"
ENGINE=$(command -v podman || command -v docker)
PSQL="sudo $ENGINE exec -i footballhome_db psql -U footballhome_user -d footballhome -v ON_ERROR_STOP=1 -q"
python3 load.py  | $PSQL
python3 ncaa.py  | $PSQL
python3 usa_women.py | $PSQL
python3 deepen.py "$@" | $PSQL
python3 clubs.py "$@" | $PSQL
python3 league_clubs.py | $PSQL   # every league article's clubs + divisions (long: ~1,200 articles, cached)
