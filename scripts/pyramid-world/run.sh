#!/bin/sh
# Rebuild every world pyramid (migs 5216/5260/5270): the competitions list, NCAA, then each country's own
# "<X> football league system" article for the deeper levels, then the club lists (clubs.py), each league's article (league_clubs.py) and its current season (season_clubs.py), country by country (by_country.sh). Args (--cache DIR) go to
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
# each league's article + its current season, ONE COUNTRY AT A TIME: loaded before the next starts (owner 12/03)
rm -f "${FH_WIKI_CACHE:-$HOME/.cache/fh-pyramid-wiki}/countries-done.txt"
./by_country.sh
