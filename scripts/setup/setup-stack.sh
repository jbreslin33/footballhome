#!/bin/bash
# scripts/setup/setup-stack.sh — build the containers, start them, put the
# database back, run migrations.  The last setup.sh step.
#
# Owner 12/01: "i should be able to git clone footballhome and then run
# setup.sh and the server should be back up. barring things like pointing
# dns that are outside the scope."  Before this, setup.sh ended by telling
# you to run `sudo make rebuild` (destructive, and it loads an empty schema,
# not the club's data).
#
#   1. images: db, frontend via podman-compose; backend and game with plain
#      podman (they need --build-context shared=, which podman-compose 1.0.6
#      ignores)
#   2. podman-compose up -d (every service; restart: always)
#   3. the persistent builder container, so `make deploy` is incremental
#   4. database: if it holds only the image's seed (not the club's data) and the backup key is in place
#      (~/.config/footballhome/backup-age-key.txt, from the password
#      manager), scripts/restore-db.sh loads the newest off-site backup.
#      A database that already has data is never touched.
#   5. migrations newer than the backup, then a backend restart so it
#      starts against the restored data
#
# Idempotent: on a running server it rebuilds images and restarts, nothing
# else.  Linux only.
set -e
source "$(dirname "$0")/_lib.sh"
REPO_ROOT="$(setup_repo_root)"
cd "$REPO_ROOT"

[ "$OS_TYPE" = "Linux" ] || { print_status "setup-stack: Linux only, skipping"; exit 0; }
[ -f env ] || { print_error "setup-stack: ./env missing — run the age step first"; exit 1; }

COMPOSE="$(command -v podman-compose || true)"
[ -n "$COMPOSE" ] || COMPOSE="$HOME/.local/bin/podman-compose"
[ -x "$COMPOSE" ] || { print_error "setup-stack: podman-compose not found (setup-podman step)"; exit 1; }
compose() { if [ "$EUID" -ne 0 ]; then sudo "$COMPOSE" --env-file env "$@"; else "$COMPOSE" --env-file env "$@"; fi; }
FH_USER="${SUDO_USER:-$USER}"; [ "$FH_USER" = root ] && FH_USER=jbreslin
FH_HOME=$(getent passwd "$FH_USER" | cut -d: -f6)

print_status "Building images (db, frontend)..."
compose build db frontend
# The game image needs --build-context shared= too (game/Dockerfile: COPY --from=shared), which
# podman-compose 1.0.6 can't pass: `compose build footballhome_game` died with "no stage or image found
# with that name" on a box that had no image yet, and took the rest of this step with it (rebuild audit
# 12/05).  Same rule as the backend: build only when there is no image; new engine code: make game-deploy.
if run_podman image exists footballhome_footballhome_game; then
  print_success "Game image present — not rebuilding (new code: make game-deploy)"
else
  print_status "Building game image (full build, a few minutes)..."
  run_podman build --build-context shared="$REPO_ROOT/shared" -t footballhome_footballhome_game ./game
fi
# The full hermetic backend build only when there is no backend image yet (a fresh box).  On a live box
# a re-run must not spend ~10 min of CPU rebuilding what `make deploy` keeps current — new C++ ships
# with make deploy (or make deploy-clean), not with setup.sh (owner 12/04: safe to run at any time).
if run_podman image exists footballhome_backend; then
  print_success "Backend image present — not rebuilding (new code: make deploy)"
else
  print_status "Building backend image (full build, a few minutes)..."
  run_podman build --build-context shared="$REPO_ROOT/shared" -t footballhome_backend ./backend
fi

print_status "Starting every service..."
compose up -d

# builder-up recreates the container, throwing away its object files (the next deploy then compiles
# everything) — only when it isn't running already.  After a base-image/package change: make builder-up.
if run_podman ps --format '{{.Names}}' | grep -q '^footballhome_builder$'; then
  print_success "Incremental-build container running — kept"
else
  print_status "Starting the incremental-build container..."
  make builder-up
fi

# Over TCP on purpose: while the image is still filling a new volume with its seed (3–4 min on this
# disk) its temporary server answers on the socket only — "ready" there, and a restore begun then is
# cut off when that server stops.  127.0.0.1 answers only once the real server is up.
print_status "Waiting for Postgres (a new volume loads the image's seed first, a few minutes)..."
PG_UP=0
for i in $(seq 1 300); do
  if run_podman exec footballhome_db sh -c 'pg_isready -h 127.0.0.1 -U "$POSTGRES_USER" -d "$POSTGRES_DB"' > /dev/null 2>&1; then PG_UP=1; break; fi
  sleep 2
done
[ "$PG_UP" = 1 ] || { print_error "setup-stack: Postgres did not come up in 10 min (sudo podman logs footballhome_db) — re-run: ./setup.sh --only stack"; exit 1; }
db_q() { run_podman exec -i footballhome_db sh -c 'psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -At -v ON_ERROR_STOP=1' 2>/dev/null; }
# Is this the club's database, or the one the db image makes for itself on an empty volume?  The image
# loads database/data/ (the July seed: ~3,100 scraped persons, migrations 001–071 recorded), so "are there
# persons" said "already has club data" on a brand-new box and the restore never ran (rebuild rehearsal
# 12/05: a fresh volume answered 3128).  The club's database has thousands of migrations recorded; the
# seed can never have more than its 71.  A query that FAILED (DB not up yet, wrong role, …) must never
# read as "empty" — a re-run of setup.sh on a live box must not restore last night's backup over today's
# data (owner 12/04: setup.sh must be safe to run at any time).
REAL_MIN=500
recorded() { echo "SELECT CASE WHEN to_regclass('public.schema_migrations') IS NULL THEN 0 ELSE (SELECT count(*) FROM schema_migrations) END" | db_q; }
MIGS=$(recorded) || MIGS=""

KEY="$FH_HOME/.config/footballhome/backup-age-key.txt"
HAVE_DATA=0
if ! [[ "$MIGS" =~ ^[0-9]+$ ]]; then
  print_error "setup-stack: couldn't ask Postgres what it holds — NOT restoring anything."
  print_error "  Check the db container, then re-run: ./setup.sh --only stack"
  exit 1
elif [ "$MIGS" -ge "$REAL_MIN" ]; then
  print_success "Database already has the club's data ($MIGS migrations recorded) — not restoring"
  HAVE_DATA=1
elif [ -s "$KEY" ]; then
  print_status "New database (only the image's seed, $MIGS migrations) — restoring the newest off-site backup..."
  if sudo -u "$FH_USER" -H env YES=1 BACKUP_KEY="$KEY" bash "$REPO_ROOT/scripts/restore-db.sh"; then
    MIGS=$(recorded) || MIGS=0
    [[ "$MIGS" =~ ^[0-9]+$ ]] && [ "$MIGS" -ge "$REAL_MIN" ] && HAVE_DATA=1
  fi
  if [ "$HAVE_DATA" = 0 ]; then
    print_error "setup-stack: the restore did not bring the club's data back (see above)."
    print_error "  The site is up on the image's SEED data only.  Fix the cause, then:"
    print_error "    YES=1 bash scripts/restore-db.sh && ./setup.sh --only stack"
  fi
else
  print_warning "New database (seed only) and no backup key at $KEY."
  print_warning "  Put the key there (password manager: 'database backup key', chmod 600) and run:"
  print_warning "    ./setup.sh --only stack"
fi

# Migrations only onto the club's data: on the seed the runner would try every file since 072.
if [ "$HAVE_DATA" = 1 ]; then
  print_status "Migrations newer than the data..."
  ./database/migrations/run-migrations.sh < /dev/null \
    || print_warning "setup-stack: migrations not applied (a failure, or stale files — make migrate-status, docs/RUNBOOK.md)"
else
  print_warning "Skipping migrations: no club data in the database yet."
fi

print_status "Restarting backend + frontend against the data..."
make restart-backend

print_success "Stack up: http://localhost:3000 (public site once DNS + nginx cert are in place)"
