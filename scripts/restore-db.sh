#!/bin/bash
# Restore the database from the off-site backup (scripts/backup-offsite.sh).
#
# Owner 12/01: "i should be able to git clone footballhome and then run
# setup.sh and the server should be back up."  This is the database half:
# newest (or a named) daily dump, then every blob table's rows.
#
#   bash scripts/restore-db.sh                      # newest daily → live DB
#   bash scripts/restore-db.sh 20261201             # that day
#   TARGET_DB=fh_restore_test bash scripts/restore-db.sh   # scratch DB (made if missing)
#
# Needs: footballhome_db running (make up), the backup key file
# (password manager → $BACKUP_KEY, default ~/.config/footballhome/
# backup-age-key.txt), and read access to jbreslin33/footballhome-backups
# (cloned to $RESTORE_DIR if not there already).
# The live DB is overwritten (pg_restore --clean): it asks first unless
# YES=1.  Run `make migrate` afterwards for migrations newer than the dump.
set -euo pipefail

REMOTE=https://github.com/jbreslin33/footballhome-backups.git
CONTAINER=footballhome_db
RESTORE_DIR=${RESTORE_DIR:-$HOME/fh-restore}
BACKUP_KEY=${BACKUP_KEY:-$HOME/.config/footballhome/backup-age-key.txt}
DAY=${1:-}

pg() { if [ "$(id -u)" = 0 ]; then podman "$@"; else sudo -n podman "$@" 2>/dev/null || sudo podman "$@"; fi; }
DB_USER=$(pg exec "$CONTAINER" sh -c 'echo "$POSTGRES_USER"')
LIVE_DB=$(pg exec "$CONTAINER" sh -c 'echo "$POSTGRES_DB"')
TARGET_DB=${TARGET_DB:-$LIVE_DB}
psql_db() { pg exec -i "$CONTAINER" psql -U "$DB_USER" -d "$1" -At -v ON_ERROR_STOP=1 "${@:2}"; }

[ -s "$BACKUP_KEY" ] || { echo "ERROR: backup key not found at $BACKUP_KEY (set BACKUP_KEY=…)" >&2; exit 1; }
command -v age > /dev/null || { echo "ERROR: age not installed (setup.sh --only base)" >&2; exit 1; }

if [ -d "$RESTORE_DIR/.git" ]; then
    git -C "$RESTORE_DIR" fetch -q --depth 1 origin main && git -C "$RESTORE_DIR" reset -q --hard origin/main
else
    git clone -q --depth 1 "$REMOTE" "$RESTORE_DIR"
fi
[ -n "$DAY" ] || DAY=$(ls "$RESTORE_DIR/daily" | sort | tail -1)
DUMP_DIR="$RESTORE_DIR/daily/$DAY"
[ -d "$DUMP_DIR" ] || DUMP_DIR="$RESTORE_DIR/weekly/$DAY"
[ -d "$DUMP_DIR" ] || { echo "ERROR: no backup for $DAY in $RESTORE_DIR" >&2; exit 1; }
echo "Restoring $DUMP_DIR → database '$TARGET_DB'"

if [ "$TARGET_DB" = "$LIVE_DB" ] && [ "${YES:-0}" != 1 ]; then
    read -r -p "This OVERWRITES the live database '$LIVE_DB'. Type yes: " ok
    [ "$ok" = yes ] || { echo "Stopped."; exit 1; }
fi
if [ "$TARGET_DB" != "$LIVE_DB" ]; then
    echo "SELECT 1 FROM pg_database WHERE datname = '$TARGET_DB'" | psql_db postgres | grep -q 1 \
        || echo "CREATE DATABASE \"$TARGET_DB\";" | psql_db postgres > /dev/null
fi

( cd "$DUMP_DIR" && sha256sum --quiet -c SHA256SUMS )
cat "$DUMP_DIR"/footballhome.dump.age.part-* | age -d -i "$BACKUP_KEY" \
    | pg exec -i "$CONTAINER" pg_restore -U "$DB_USER" -d "$TARGET_DB" --clean --if-exists --no-owner \
    || echo "(pg_restore reported warnings above — usually harmless 'does not exist' notes on a fresh DB)"

# Blob tables: their data is not in the dump; one folder per key.
if [ -d "$RESTORE_DIR/blobs" ]; then
    for tdir in "$RESTORE_DIR"/blobs/*/; do
        tbl=$(basename "$tdir"); n=0
        echo "TRUNCATE $tbl;" | psql_db "$TARGET_DB" > /dev/null
        for kdir in "$tdir"*/; do
            [ -f "$kdir/SHA256SUMS" ] || continue
            ( cd "$kdir" && sha256sum --quiet -c SHA256SUMS )
            cat "$kdir"/rows.copy.age.part-* | age -d -i "$BACKUP_KEY" \
                | psql_db "$TARGET_DB" -c "COPY $tbl FROM STDIN WITH (FORMAT binary)" > /dev/null
            n=$((n + 1))
        done
        echo "  $tbl: $n key(s), $(echo "SELECT count(*) FROM $tbl" | psql_db "$TARGET_DB") row(s)"
    done
fi

echo "Done. Tables: $(echo "SELECT count(*) FROM pg_tables WHERE schemaname = 'public'" | psql_db "$TARGET_DB")," \
     "persons: $(echo "SELECT count(*) FROM persons" | psql_db "$TARGET_DB")"
[ "$TARGET_DB" = "$LIVE_DB" ] && echo "Next: make migrate (migrations newer than $DAY), then make deploy."
exit 0
