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
#   1. images: db, frontend, game via podman-compose; backend with plain
#      podman (it needs --build-context shared=, which podman-compose 1.0.6
#      ignores)
#   2. podman-compose up -d (every service; restart: always)
#   3. the persistent builder container, so `make deploy` is incremental
#   4. database: if it has no club data yet and the backup key is in place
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

print_status "Building images (db, frontend, game)..."
compose build db frontend footballhome_game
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

print_status "Waiting for Postgres..."
for i in $(seq 1 60); do
  run_podman exec footballhome_db sh -c 'pg_isready -U "$POSTGRES_USER" -d "$POSTGRES_DB"' > /dev/null 2>&1 && break
  sleep 2
done
db_q() { run_podman exec -i footballhome_db sh -c 'psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -At -v ON_ERROR_STOP=1' 2>/dev/null; }
# Restore ONLY when Postgres answered and the club has no people: either no persons table yet (fresh
# volume) or zero rows.  A query that FAILED (DB not up yet, wrong role, …) must never read as "empty" —
# that used to be `|| echo 0`, i.e. a re-run of setup.sh on a live box could restore last night's backup
# over today's data (owner 12/04: setup.sh must be safe to run at any time).
PERSONS=$(echo "SELECT CASE WHEN to_regclass('public.persons') IS NULL THEN 0 ELSE (SELECT count(*) FROM persons) END" | db_q) \
  || PERSONS=""

KEY="$FH_HOME/.config/footballhome/backup-age-key.txt"
if ! [[ "$PERSONS" =~ ^[0-9]+$ ]]; then
  print_error "setup-stack: couldn't ask Postgres how many people it holds — NOT restoring anything."
  print_error "  Check the db container, then re-run: ./setup.sh --only stack"
  exit 1
elif [ "$PERSONS" -gt 0 ]; then
  print_success "Database already has club data ($PERSONS persons) — not restoring"
elif [ -s "$KEY" ]; then
  print_status "Empty database — restoring the newest off-site backup..."
  sudo -u "$FH_USER" -H env YES=1 BACKUP_KEY="$KEY" bash "$REPO_ROOT/scripts/restore-db.sh"
else
  print_warning "Empty database and no backup key at $KEY."
  print_warning "  Put the key there (password manager: 'database backup key', chmod 600) and run:"
  print_warning "    YES=1 bash scripts/restore-db.sh && make migrate && make restart-backend"
fi

print_status "Migrations newer than the data..."
./database/migrations/run-migrations.sh < /dev/null || print_warning "setup-stack: a migration failed — see above"

print_status "Restarting backend + frontend against the data..."
make restart-backend

print_success "Stack up: http://localhost:3000 (public site once DNS + nginx cert are in place)"
