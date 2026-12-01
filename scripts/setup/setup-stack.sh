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
print_status "Building backend image (full build, a few minutes)..."
run_podman build --build-context shared="$REPO_ROOT/shared" -t footballhome_backend ./backend

print_status "Starting every service..."
compose up -d

print_status "Starting the incremental-build container..."
make builder-up

print_status "Waiting for Postgres..."
for i in $(seq 1 60); do
  run_podman exec footballhome_db sh -c 'pg_isready -U "$POSTGRES_USER" -d "$POSTGRES_DB"' > /dev/null 2>&1 && break
  sleep 2
done
db_q() { run_podman exec -i footballhome_db sh -c 'psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -At' 2>/dev/null; }
PERSONS=$(echo "SELECT count(*) FROM persons" | db_q || echo 0)
PERSONS=${PERSONS:-0}

KEY="$FH_HOME/.config/footballhome/backup-age-key.txt"
if [ "$PERSONS" -gt 0 ] 2>/dev/null; then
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
