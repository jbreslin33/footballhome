#!/bin/bash
# ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
# Forward-Only Migration Runner — procedure: docs/RUNBOOK.md
# ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
#
# Applies unapplied SQL migrations in numeric order and records each one
# in schema_migrations (filename = the key).  Safe to re-run.
#
#   run-migrations.sh                  apply every pending file (make migrate)
#   run-migrations.sh --status         list pending files, change nothing (make migrate-status)
#   run-migrations.sh --only FILE      apply ONE file + record it (make migrate-one F=FILE)
#   run-migrations.sh --record FILE "why"   record a file as applied WITHOUT running it
#                                       (it was applied by hand, or must never run)
#
# STALE GUARD (owner 12/04: 66 files had been applied by hand and never
# recorded, so a plain `make migrate` would have re-run all of them on live
# data).  A pending file that git committed more than an hour before the
# newest recorded migration is "stale": almost certainly hand-applied and
# unrecorded, or skipped on purpose.  A full run refuses to apply ANYTHING
# while one exists and lists them.  Resolve each one: check the DB, then
# --record it, or --only it if it really is new.
#
# Every podman exec that takes no stdin runs WITHOUT -i: with -i it waits
# for stdin EOF and hangs under a tool shell whose stdin never closes.
# ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

# Auto-detect container engine. This host runs rootful Podman; plain
# `podman exec` points at the wrong namespace and cannot see app containers.
if command -v podman >/dev/null 2>&1; then
    ENGINE="sudo podman"
else
    ENGINE=$(command -v docker 2>/dev/null)
fi
# Per-developer stacks use footballhome_db_<slug>; override with FH_DB_CONTAINER.
DB_CONTAINER="${FH_DB_CONTAINER:-footballhome_db}"
PSQL_ARGS="-U footballhome_user -d footballhome"
q()      { $ENGINE exec "$DB_CONTAINER" psql $PSQL_ARGS -tA -v ON_ERROR_STOP=1 -c "$1" < /dev/null; }
run_file() { $ENGINE exec -i "$DB_CONTAINER" psql $PSQL_ARGS -v ON_ERROR_STOP=1 < "$1"; }
sqlq()   { printf "%s" "$1" | sed "s/'/''/g"; }

MODE=apply; TARGET=""; NOTE=""
case "${1:-}" in
    --status) MODE=status ;;
    --only)   MODE=only;   TARGET="$(basename "${2:-}")" ;;
    --record) MODE=record; TARGET="$(basename "${2:-}")"; NOTE="${3:-}" ;;
    "") ;;
    *) echo "usage: $0 [--status | --only FILE | --record FILE \"why\"]"; exit 2 ;;
esac

ensure_table() {
    q "CREATE TABLE IF NOT EXISTS schema_migrations (
           id SERIAL PRIMARY KEY,
           filename VARCHAR(255) NOT NULL UNIQUE,
           applied_at TIMESTAMPTZ NOT NULL DEFAULT NOW());
       ALTER TABLE schema_migrations ADD COLUMN IF NOT EXISTS note text;" > /dev/null
}

record() {   # <filename> [note]
    q "INSERT INTO schema_migrations (filename, note) VALUES ('$(sqlq "$1")', NULLIF('$(sqlq "${2:-}")', ''))
       ON CONFLICT (filename) DO NOTHING;" > /dev/null
}

apply_one() {   # <filename>
    echo "   ▶ Applying: $1"
    if ! run_file "$SCRIPT_DIR/$1"; then
        echo "   ✗ FAILED: $1 (not recorded as applied — fix the migration and re-run)"
        exit 1
    fi
    record "$1"
    echo "   ✓ Applied + recorded: $1"
}

# Pending = files on disk with no schema_migrations row, numeric order.
pending() {
    local applied; applied="$(q "SELECT filename FROM schema_migrations")"
    ls "$SCRIPT_DIR"/[0-9]*.sql | xargs -n1 basename | sort -V | grep -vxF -f <(echo "$applied") || true
}

# Unix time git first committed a file; empty when untracked (brand new).
added_at() { git -C "$REPO_ROOT" log --diff-filter=A --format=%ct -1 -- "database/migrations/$1" 2>/dev/null; }

stale_list() {   # files in "$@" committed > 1 h before the newest recorded migration
    local newest; newest="$(q "SELECT COALESCE(extract(epoch FROM max(applied_at))::bigint, 0) FROM schema_migrations")"
    for f in "$@"; do
        local t; t="$(added_at "$f")"
        [ -n "$t" ] && [ "$t" -lt $((newest - 3600)) ] && echo "$f"
    done
    return 0
}

case "$MODE" in
status)
    mapfile -t P < <(pending)
    if [ ${#P[@]} -eq 0 ]; then echo "✓ No pending migrations"; exit 0; fi
    mapfile -t ST < <(stale_list "${P[@]}")
    echo "Pending migrations (${#P[@]}):"
    for f in "${P[@]}"; do
        if printf '%s\n' "${ST[@]}" | grep -qxF "$f"; then echo "   ⚠ STALE  $f   (committed before newer migrations were recorded, never recorded itself — check the DB, then record it or apply it)"
        else echo "   •        $f"; fi
    done
    [ ${#ST[@]} -eq 0 ] || exit 1
    ;;
only)
    [ -f "$SCRIPT_DIR/$TARGET" ] || { echo "✗ no such migration: $TARGET"; exit 2; }
    ensure_table
    [ "$(q "SELECT 1 FROM schema_migrations WHERE filename = '$(sqlq "$TARGET")'")" = "1" ] && { echo "✓ Already applied: $TARGET"; exit 0; }
    apply_one "$TARGET"
    ;;
record)
    [ -f "$SCRIPT_DIR/$TARGET" ] || { echo "✗ no such migration: $TARGET"; exit 2; }
    [ -n "$NOTE" ] || { echo "✗ say why it is recorded without running: --record FILE \"applied by hand 12/04\""; exit 2; }
    ensure_table
    record "$TARGET" "$NOTE"
    echo "✓ Recorded (not run): $TARGET — $NOTE"
    ;;
apply)
    echo "🔎 Ensuring schema_migrations exists..."
    ensure_table
    echo "📋 Checking migrations..."
    mapfile -t P < <(pending)
    if [ ${#P[@]} -eq 0 ]; then echo "✓ No new migrations"; exit 0; fi
    mapfile -t ST < <(stale_list "${P[@]}")
    if [ ${#ST[@]} -gt 0 ]; then
        echo "✗ Refusing to run: ${#ST[@]} pending file(s) were committed before newer migrations were recorded, yet never recorded themselves."
        echo "  They were probably applied by hand (or skipped on purpose) — running them again could"
        echo "  duplicate rows or undo later changes.  Nothing was applied.  For each one:"
        printf '     %s\n' "${ST[@]}"
        echo "  check the database, then"
        echo "     make migrate-record F=<file> NOTE=\"already applied by hand\"   (or: never run)"
        echo "     make migrate-one F=<file>                                    (it really is new)"
        echo "  See docs/RUNBOOK.md → Migrations."
        exit 1
    fi
    for f in "${P[@]}"; do apply_one "$f"; done
    echo "✓ Applied ${#P[@]} migration(s)"
    ;;
esac
