#!/usr/bin/env bash
# Print the order for shipping a change on the live checkout.
# Safe to run anywhere: it changes nothing.  Source of truth: docs/RUNBOOK.md.
set -euo pipefail

cat <<'TXT'
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
Football Home — ship a change  (docs/RUNBOOK.md → The order for any change)
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

In /srv/footballhome (the live checkout):

  1. DB change?      ls database/migrations | sort -V | tail -3   (next free number)
                     write database/migrations/NNNN-what.sql
                     make migrate-one F=NNNN-what.sql             (applies + records)
  2. Backend C++?    make deploy        then verify the container is new
  3. Frontend?       bump ?v= on the script in frontend/index.html
  4. Hard-refresh footballhome.org and check it.
  5. git add <your files> && git commit && git push origin main

Health:  make migrate-status · make deploy-status · bash scripts/setup/check.sh
Never:   psql < file by hand · make migrate without migrate-status · make rebuild
━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
TXT
