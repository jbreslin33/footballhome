#!/bin/bash
# Restore the database from the off-site backup (scripts/backup-offsite.sh).
#
# Owner 12/01: "i should be able to git clone footballhome and then run
# setup.sh and the server should be back up."  This is the database half:
# newest (or a named) daily dump, then every blob table's rows.
#
#   bash scripts/restore-db.sh                      # newest complete daily → live DB
#   bash scripts/restore-db.sh 20261201             # that day
#   TARGET_DB=fh_restore_test bash scripts/restore-db.sh   # scratch DB (made if missing)
#
# Needs: footballhome_db running (make up), the backup key file
# (password manager → $BACKUP_KEY, default ~/.config/footballhome/
# backup-age-key.txt), and read access to jbreslin33/footballhome-backups —
# a PRIVATE repo: git asks for the GitHub user + a personal access token
# unless one is stored (git config --global credential.helper store).
# Cloned to $RESTORE_DIR if not there already.  SKIP_FETCH=1 uses
# $RESTORE_DIR exactly as it is on disk (a copy brought over by hand, or this
# box's own ~/footballhome-backups-offsite when GitHub is unreachable).
#
# HOW the live database is replaced (rewritten 12/05 after a rebuild
# rehearsal): the dump is loaded into a NEW, empty database next to the live
# one, checked, and only then swapped in by renaming.  The old way
# (pg_restore --clean over the live database) failed on a new server: the db
# image fills an empty volume with the July seed schema, seed-only tables
# hang off persons/teams, so those two could not be dropped and re-made and
# their rows never loaded — and the script called the errors "usually
# harmless".  Now any pg_restore error stops the script BEFORE the swap: the
# live database is untouched until the new one is whole.  The database it
# replaces is kept as <name>_replaced_<stamp> (drop it when satisfied).
# It asks first unless YES=1.  Run `make migrate` afterwards for migrations
# newer than the dump.
set -euo pipefail

REMOTE=https://github.com/jbreslin33/footballhome-backups.git
CONTAINER=${CONTAINER:-footballhome_db}
RESTORE_DIR=${RESTORE_DIR:-$HOME/fh-restore}
BACKUP_KEY=${BACKUP_KEY:-$HOME/.config/footballhome/backup-age-key.txt}
DAY=${1:-}

# Which sudo form works is decided ONCE.  It used to be "sudo -n podman … 2>/dev/null || sudo podman …"
# per call: a pg_restore that failed had its errors thrown away, then ran a second time on a stream
# that was already used up ("input file is too short") — the real error never showed (12/05).
if [ "$(id -u)" = 0 ]; then SUDO=()
elif sudo -n podman version > /dev/null 2>&1; then SUDO=(sudo -n)
else SUDO=(sudo); fi
pg() { "${SUDO[@]}" podman "$@"; }
DB_USER=$(pg exec "$CONTAINER" sh -c 'echo "$POSTGRES_USER"')
LIVE_DB=$(pg exec "$CONTAINER" sh -c 'echo "$POSTGRES_DB"')
TARGET_DB=${TARGET_DB:-$LIVE_DB}
psql_db() { pg exec -i "$CONTAINER" psql -U "$DB_USER" -d "$1" -At -v ON_ERROR_STOP=1 "${@:2}"; }

[ -s "$BACKUP_KEY" ] || { echo "ERROR: backup key not found at $BACKUP_KEY (set BACKUP_KEY=…)" >&2; exit 1; }
command -v age > /dev/null || { echo "ERROR: age not installed (setup.sh --only age)" >&2; exit 1; }

if [ "${SKIP_FETCH:-0}" = 1 ]; then
    [ -d "$RESTORE_DIR/daily" ] || { echo "ERROR: SKIP_FETCH=1 but no $RESTORE_DIR/daily" >&2; exit 1; }
    echo "Using the backup copy already on disk: $RESTORE_DIR"
else
    # GitHub holds each day as its own branch (daily/<date>, weekly/<date>) and the blob folders as
    # branch blobs (backup-offsite.sh, 12/05): fetch the newest day (or the one asked for) + blobs.
    # Until 12/05 everything was folders on main — still read when there are no day branches.
    mkdir -p "$RESTORE_DIR"
    [ -d "$RESTORE_DIR/.git" ] || git -C "$RESTORE_DIR" init -q
    git -C "$RESTORE_DIR" remote get-url origin > /dev/null 2>&1 || git -C "$RESTORE_DIR" remote add origin "$REMOTE"
    HEADS=$(git -C "$RESTORE_DIR" ls-remote --heads origin) || {
        echo "ERROR: could not read $REMOTE" >&2
        echo "  It is a private repo.  Store a GitHub credential for this user, then run this again:" >&2
        echo "    git config --global credential.helper store" >&2
        echo "    git ls-remote $REMOTE     # user: jbreslin33, password: a personal access token" >&2
        exit 1; }
    # take() overwrites files in $RESTORE_DIR — it must be the backups clone and nothing else.  (12/05: these
    # two git commands, run by mistake in the code checkout, reset every uncommitted file there.)
    [ "$(git -C "$RESTORE_DIR" rev-parse --show-toplevel 2>/dev/null)" = "$(cd "$RESTORE_DIR" && pwd -P)" ] \
        && [ "$(git -C "$RESTORE_DIR" remote get-url origin)" = "$REMOTE" ] \
        || { echo "ERROR: $RESTORE_DIR is not a clone of $REMOTE — refusing to fetch into it" >&2; exit 1; }
    take() { git -C "$RESTORE_DIR" fetch -q --depth 1 origin "refs/heads/$1" && git -C "$RESTORE_DIR" checkout -q FETCH_HEAD -- .; }
    if [ -n "$DAY" ]; then WANT=$(echo "$HEADS" | grep -oE "refs/heads/(daily|weekly)/$DAY\$" | sed 's#refs/heads/##' | head -1)
    else WANT=$(echo "$HEADS" | grep -oE 'refs/heads/daily/[0-9]+$' | sed 's#refs/heads/##' | sort -r); fi
    if [ -n "$WANT" ]; then
        for b in $WANT; do
            echo "Fetching $b..."
            take "$b"
            [ -f "$RESTORE_DIR/$b/SHA256SUMS" ] && break      # a day still arriving has none: try the one before
        done
        echo "$HEADS" | grep -q 'refs/heads/blobs$' && { echo "Fetching blobs..."; take blobs; }
    else
        echo "No day branches on GitHub — reading the old layout on main..."
        take main
    fi
fi

# A day is complete when every part its SHA256SUMS names is there and intact
# (the backup arrives on GitHub in several pushes — a day still arriving, or
# one whose upload died, is skipped for the newest whole one).
day_ok() { [ -f "$1/SHA256SUMS" ] && ( cd "$1" && sha256sum --quiet -c SHA256SUMS > /dev/null 2>&1 ); }
if [ -n "$DAY" ]; then
    DUMP_DIR="$RESTORE_DIR/daily/$DAY"
    [ -d "$DUMP_DIR" ] || DUMP_DIR="$RESTORE_DIR/weekly/$DAY"
    [ -d "$DUMP_DIR" ] || { echo "ERROR: no backup for $DAY in $RESTORE_DIR" >&2; exit 1; }
    day_ok "$DUMP_DIR" || { echo "ERROR: $DUMP_DIR is incomplete or damaged (SHA256SUMS)" >&2; exit 1; }
else
    DUMP_DIR=""
    for d in $(ls "$RESTORE_DIR/daily" 2>/dev/null | sort -r); do
        if day_ok "$RESTORE_DIR/daily/$d"; then DUMP_DIR="$RESTORE_DIR/daily/$d"; DAY=$d; break; fi
        echo "  (daily/$d is incomplete — skipping it)"
    done
    [ -n "$DUMP_DIR" ] || { echo "ERROR: no complete daily backup in $RESTORE_DIR/daily" >&2; exit 1; }
fi
echo "Restoring $DUMP_DIR → database '$TARGET_DB'"

if [ "$TARGET_DB" = "$LIVE_DB" ] && [ "${YES:-0}" != 1 ]; then
    read -r -p "This REPLACES the live database '$LIVE_DB' (the old one is kept under another name). Type yes: " ok
    [ "$ok" = yes ] || { echo "Stopped."; exit 1; }
fi

# Where the dump is loaded: a new empty database for the live target (swapped
# in at the end), the named scratch database otherwise.
if [ "$TARGET_DB" = "$LIVE_DB" ]; then
    LOAD_DB="${LIVE_DB}_restoring"
    echo "DROP DATABASE IF EXISTS \"$LOAD_DB\";" | psql_db postgres > /dev/null
    echo "CREATE DATABASE \"$LOAD_DB\" TEMPLATE template0;" | psql_db postgres > /dev/null
    CLEAN=()
else
    LOAD_DB="$TARGET_DB"
    echo "SELECT 1 FROM pg_database WHERE datname = '$TARGET_DB'" | psql_db postgres | grep -q 1 \
        || echo "CREATE DATABASE \"$TARGET_DB\" TEMPLATE template0;" | psql_db postgres > /dev/null
    CLEAN=(--clean --if-exists)
fi

# synchronous_commit=off for the load only: thousands of small statements each waited on a disk flush
# (minutes of nothing on this box's spinning disk); a crash mid-load just means running this again.
ERRLOG=$(mktemp)
set +e
cat "$DUMP_DIR"/footballhome.dump.age.part-* | age -d -i "$BACKUP_KEY" \
    | pg exec -i -e PGOPTIONS="-c synchronous_commit=off" "$CONTAINER" \
        pg_restore -U "$DB_USER" -d "$LOAD_DB" "${CLEAN[@]}" --no-owner 2> "$ERRLOG"
RC=("${PIPESTATUS[@]}")
set -e
NERR=$(grep -c '^pg_restore: error' "$ERRLOG" || true)
if [ "${RC[1]}" != 0 ]; then
    echo "ERROR: could not decrypt the dump (wrong backup key?)" >&2; head -5 "$ERRLOG" >&2; exit 1
fi
if [ "$NERR" != 0 ] || [ "${RC[2]}" != 0 ]; then
    echo "pg_restore: $NERR error(s) (exit ${RC[2]}); the first ones:" >&2
    grep -A3 '^pg_restore: error' "$ERRLOG" | head -40 >&2
    if [ "$TARGET_DB" = "$LIVE_DB" ]; then
        echo "ERROR: the dump did not load cleanly — the live database '$LIVE_DB' was NOT touched." >&2
        echo "  The partial load is in '$LOAD_DB'; full error list: $ERRLOG" >&2
        exit 1
    fi
    echo "(scratch target: carrying on — full list in $ERRLOG)" >&2
else
    rm -f "$ERRLOG"
fi

# Blob tables: their data is not in the dump; one folder per key.
if [ -d "$RESTORE_DIR/blobs" ]; then
    for tdir in "$RESTORE_DIR"/blobs/*/; do
        tbl=$(basename "$tdir"); n=0
        echo "TRUNCATE $tbl;" | psql_db "$LOAD_DB" > /dev/null
        for kdir in "$tdir"*/; do
            [ -f "$kdir/SHA256SUMS" ] || continue
            ( cd "$kdir" && sha256sum --quiet -c SHA256SUMS )
            cat "$kdir"/rows.copy.age.part-* | age -d -i "$BACKUP_KEY" \
                | psql_db "$LOAD_DB" -c "COPY $tbl FROM STDIN WITH (FORMAT binary)" > /dev/null
            n=$((n + 1))
        done
        echo "  $tbl: $n key(s), $(echo "SELECT count(*) FROM $tbl" | psql_db "$LOAD_DB") row(s)"
    done
fi

# Database-level settings are not part of a dump (pg_dump of one database
# leaves ALTER DATABASE … SET out): the backup lists them in db-settings.sql.
# Older backups have no such file — then the one setting the club's database
# carried when this was written: jit = off (mig 1458, calendar speed).
if [ -f "$DUMP_DIR/db-settings.sql" ]; then
    sed "s/@DB@/\"$LOAD_DB\"/g" "$DUMP_DIR/db-settings.sql" | psql_db postgres > /dev/null
else
    echo "ALTER DATABASE \"$LOAD_DB\" SET jit = off;" | psql_db postgres > /dev/null
fi

PERSONS=$(echo "SELECT count(*) FROM persons" | psql_db "$LOAD_DB")
MIGS=$(echo "SELECT count(*) FROM schema_migrations" | psql_db "$LOAD_DB")
TABLES=$(echo "SELECT count(*) FROM pg_tables WHERE schemaname = 'public'" | psql_db "$LOAD_DB")
echo "Loaded: $TABLES tables, $PERSONS persons, $MIGS migrations recorded"

if [ "$TARGET_DB" = "$LIVE_DB" ]; then
    [ "$PERSONS" -gt 0 ] && [ "$MIGS" -gt 0 ] || { echo "ERROR: the loaded database is empty — live database NOT touched" >&2; exit 1; }
    OLD="${LIVE_DB}_replaced_$(date +%Y%m%d_%H%M%S)"
    # Swap: nobody may be connected to either while they are renamed, so the
    # live one stops taking connections first (the backend would reconnect
    # in the gap), then both are renamed.  The backend's connections are
    # dropped; setup-stack / the caller restarts it.
    echo "ALTER DATABASE \"$LIVE_DB\" ALLOW_CONNECTIONS false;" | psql_db postgres > /dev/null
    if ! psql_db postgres > /dev/null <<SQL
SELECT pg_terminate_backend(pid) FROM pg_stat_activity
 WHERE datname IN ('$LIVE_DB', '$LOAD_DB') AND pid <> pg_backend_pid();
SELECT pg_sleep(1);
ALTER DATABASE "$LIVE_DB" RENAME TO "$OLD";
ALTER DATABASE "$LOAD_DB" RENAME TO "$LIVE_DB";
SQL
    then
        # put things back as they were: whichever database still has the live name takes connections again
        echo "ALTER DATABASE \"$LIVE_DB\" ALLOW_CONNECTIONS true;" | psql_db postgres > /dev/null 2>&1 || true
        echo "ERROR: could not swap the restored database in.  '$LIVE_DB' is as it was; the restored copy is" >&2
        echo "  '$LOAD_DB' (or, if the first rename went through, the old one is '$OLD')." >&2
        exit 1
    fi
    echo "Done. '$LIVE_DB' is now the backup of $DAY.  What it replaced is kept as '$OLD' (closed to connections):"
    echo "  drop it when satisfied:  DROP DATABASE \"$OLD\";   (psql -d postgres)"
    echo "Next: make migrate (migrations newer than $DAY), then make restart-backend."
else
    echo "Done (scratch database '$TARGET_DB')."
fi
exit 0
