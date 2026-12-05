#!/bin/sh
# One country at a time: download its league + current-season articles, LOAD them into the DB, and only then start
# the next country (owner 12/03 "don't do next one till you get upload" · "that will keep from getting ahead with
# nothing to show"). Each finished country is on #pyramid right away; a stop or rate-limit loses nothing.
# Done countries are listed in $DONE, so a rerun picks up where it stopped (delete the file to redo all).
# Emptiest countries go first. Wikipedia fetches are slow on purpose (wiki.py: 3 s apart, cached).
#   usage: by_country.sh [slug …]      (no args = every non-USA pyramid)
set -e
cd "$(dirname "$0")"
ENGINE=$(command -v podman || command -v docker)
PSQL="sudo $ENGINE exec -i footballhome_db psql -U footballhome_user -d footballhome -v ON_ERROR_STOP=1 -q"
DONE=${FH_PYRAMID_DONE:-$HOME/.cache/fh-pyramid-wiki/countries-done.txt}
mkdir -p "$(dirname "$DONE")"; touch "$DONE"
clubs() { $PSQL -At -c "SELECT count(*) FROM world_pyramid_clubs c JOIN world_pyramids p ON p.id = c.pyramid_id WHERE p.slug = '$1'"; }

if [ $# -gt 0 ]; then SLUGS="$*"; else
  SLUGS=$($PSQL -At -c "SELECT p.slug FROM world_pyramids p WHERE p.slug !~ '^usa'
                         ORDER BY (SELECT count(*) FROM world_pyramid_clubs c WHERE c.pyramid_id = p.id), p.slug")
fi
total=$(echo $SLUGS | wc -w); n=0
for s in $SLUGS; do
  n=$((n + 1))
  if [ $# -eq 0 ] && grep -qx "$s" "$DONE"; then continue; fi
  before=$(clubs "$s")
  python3 league_clubs.py --only "$s" 2>/dev/null | $PSQL
  python3 season_clubs.py --only "$s" 2>/dev/null | $PSQL
  echo "$s" >> "$DONE"
  echo "$(date '+%T') [$n/$total] $s: $before → $(clubs "$s") clubs"
done
