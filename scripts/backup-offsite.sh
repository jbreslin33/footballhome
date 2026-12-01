#!/bin/bash
# Off-site database backup to GitHub — encrypted, every day.
#
# Owner 2026-11-19: "we need the db to get backeup up to github right every
# day right?" → "we need backups so we can start on new server if needed if
# this one crashes".  The old push (whole plain .sql into git) died silently
# in October once the dump passed GitHub's 100 MB file limit.
#
# 2026-12-01: it died again, silently, from 11/24 (GitHub HTTP 500 on a
# 440 MB push) and from 11/27 (the coaching-books library, 1.6 GB of page
# images, made every nightly dump ~2 GB and the unit hit its timeout).  So:
#
#   1. NIGHTLY: pg_dump -Fc of the whole database EXCEPT the data of the
#      write-once blob tables below → age-encrypted to
#      scripts/backup-age-recipient.txt → split into 45 MB parts →
#      daily/<date>/ (last $DAILY_KEEP) and weekly/<date>/ (Sundays, last
#      $WEEKLY_KEEP).
#   2. BLOBS: each blob table's rows, one file per key (a book, a match's
#      roster PDF), COPY binary → age → blobs/<table>/<key>/.  Written only
#      when that key is new or its content fingerprint changed, so the bytes
#      upload to GitHub ONCE, not every night.  At most $BLOB_BUDGET_MB of new
#      blob files per push; the rest go in the next push (the script loops
#      push by push until caught up, or stops at $BLOB_MAX_PUSHES).
#   3. Each push is ONE fresh commit of the current tree, force-pushed: the
#      repo keeps no history past these copies, and blobs already on GitHub
#      (reachable from origin/main) are not sent again.
#   4. Heartbeat: sync_health 'backup_offsite' (mig 5219) — ok after a good
#      push, failed (with the reason) on any error, stale if it stops running;
#      shows on the sync line of the admin money/member screens.
#
# Restore: scripts/restore-db.sh (docs/disaster-recovery.md).
# Run by backup-db.sh (root) nightly; by hand as jbreslin or root:
#   bash scripts/backup-offsite.sh              # dump + blobs + push
#   bash scripts/backup-offsite.sh --blobs-only # catch up blobs, no new dump
# Exit non-zero on any failure, so the unit shows failed in systemctl.
set -euo pipefail

PROJECT_DIR=/srv/footballhome
OFFSITE=${OFFSITE:-/home/jbreslin/footballhome-backups-offsite}
REMOTE=https://github.com/jbreslin33/footballhome-backups.git
CONTAINER=footballhome_db
OWNER=jbreslin
DAILY_KEEP=3          # this box keeps 7 daily + 4 weekly plain dumps itself
WEEKLY_KEEP=4
PART_SIZE=45m
BLOB_BUDGET_MB=${BLOB_BUDGET_MB:-600}
BLOB_MAX_PUSHES=${BLOB_MAX_PUSHES:-6}
RECIPIENT_FILE="$PROJECT_DIR/scripts/backup-age-recipient.txt"
# table:key column — rows that are written once and then only read.
BLOB_TABLES=(coaching_book_pages:book_id match_official_rosters:match_id)

BLOBS_ONLY=0
[ "${1:-}" = "--blobs-only" ] && BLOBS_ONLY=1

as_owner() { if [ "$(id -un)" = "$OWNER" ]; then bash -c "$1"; else sudo -u "$OWNER" -H bash -c "$1"; fi; }
pg() { if [ "$(id -u)" = 0 ]; then podman "$@"; else sudo -n podman "$@"; fi; }
psql_q() { pg exec -i "$CONTAINER" sh -c 'psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -At -v ON_ERROR_STOP=1' ; }

beat() {  # beat <ok:true|false> [error]
    local err=${2:-}; err=${err//\'/\'\'}
    local e="NULL"; [ -n "$err" ] && e="'$err'"
    echo "SELECT fh_sync_beat('backup_offsite', $1, $e);" | psql_q > /dev/null 2>&1 || true
}
STEP="start"
trap 'rc=$?; [ $rc -ne 0 ] && beat false "off-site backup failed at: $STEP (exit $rc)"; exit $rc' EXIT

STAMP=$(date +%Y%m%d)
[ -s "$RECIPIENT_FILE" ] || { echo "ERROR: no age recipient in $RECIPIENT_FILE" >&2; exit 1; }

# The repo dir: owned by the owner (his git identity + GitHub credential).
if [ ! -d "$OFFSITE/.git" ]; then
    mkdir -p "$OFFSITE"; chown "$OWNER":footballhome "$OFFSITE" 2>/dev/null || true
    as_owner "cd '$OFFSITE' && git init -q -b main && git remote add origin '$REMOTE'"
fi
fix_owner() { [ "$(id -u)" = 0 ] && chown -R "$OWNER":footballhome "$OFFSITE" || true; }

push_tree() {  # push_tree <label>
    STEP="git push ($1)"
    fix_owner
    as_owner "
      set -e
      cd '$OFFSITE'
      git add -A
      git -c user.name='Football Home backup' -c user.email='backup@footballhome.org' \
          commit-tree \$(git write-tree) -m 'backup $STAMP ($1)' > .git/NEW_HEAD
      git update-ref refs/heads/main \$(cat .git/NEW_HEAD)
      git symbolic-ref HEAD refs/heads/main
      git push -q --force origin main
      git reflog expire --expire=now --all
      git gc -q --prune=now
    "
    echo "Pushed ($1) → $REMOTE"
}

EXCLUDES=()
for bt in "${BLOB_TABLES[@]}"; do EXCLUDES+=("--exclude-table-data=${bt%%:*}"); done

# ── 1. Nightly dump ─────────────────────────────────────────────────────
if [ "$BLOBS_ONLY" = 0 ]; then
    STEP="pg_dump"
    DAY_DIR="$OFFSITE/daily/$STAMP"
    TMP="$OFFSITE/.tmp-$STAMP"
    rm -rf "$TMP"; mkdir -p "$TMP"
    echo "Dumping (pg_dump -Fc, blob tables' data excluded) + encrypting..."
    pg exec "$CONTAINER" sh -c "pg_dump -U \"\$POSTGRES_USER\" -Fc ${EXCLUDES[*]} \"\$POSTGRES_DB\"" < /dev/null \
        | age -R "$RECIPIENT_FILE" > "$TMP/footballhome.dump.age"
    SIZE=$(stat -c %s "$TMP/footballhome.dump.age")
    [ "$SIZE" -gt 10000000 ] || { echo "ERROR: encrypted dump only $SIZE bytes — refusing to rotate" >&2; rm -rf "$TMP"; exit 1; }
    ( cd "$TMP" && split -b "$PART_SIZE" -d -a 2 footballhome.dump.age footballhome.dump.age.part- \
        && rm footballhome.dump.age && sha256sum footballhome.dump.age.part-* > SHA256SUMS )
    cat > "$TMP/README.txt" <<EOF
Football Home database, $(date '+%Y-%m-%d %H:%M %Z'), pg_dump -Fc, age-encrypted, split.
Data of ${BLOB_TABLES[*]%%:*} is NOT in here — it is in ../../blobs/.
Restore everything: scripts/restore-db.sh in the footballhome repo.
EOF
    rm -rf "$DAY_DIR"; mkdir -p "$OFFSITE/daily"; mv "$TMP" "$DAY_DIR"
    echo "Encrypted dump: $((SIZE / 1000000)) MB in $(ls "$DAY_DIR"/*.part-* | wc -l) part(s)"

    if [ "$(date +%u)" -eq 7 ]; then
        rm -rf "$OFFSITE/weekly/$STAMP"; mkdir -p "$OFFSITE/weekly"; cp -al "$DAY_DIR" "$OFFSITE/weekly/$STAMP"
    fi
    ls -1d "$OFFSITE"/daily/*/  2>/dev/null | sort | head -n -"$DAILY_KEEP"  | xargs -r rm -rf || true
    ls -1d "$OFFSITE"/weekly/*/ 2>/dev/null | sort | head -n -"$WEEKLY_KEEP" | xargs -r rm -rf || true
fi

cat > "$OFFSITE/README.md" <<EOF
# Football Home — encrypted database backups

daily/<YYYYMMDD>/ (last $DAILY_KEEP) and weekly/<YYYYMMDD>/ (Sundays, last $WEEKLY_KEEP):
pg_dump -Fc of the whole database except the data of the write-once blob
tables, encrypted with age, split into 45 MB parts.
blobs/<table>/<key>/: those tables' rows, one key per folder (COPY binary,
age-encrypted, split), uploaded once.
Only the owner's age private key opens them.  This repo is rewritten on
every push (one commit) — no history is kept.
Restore / start a new server: scripts/restore-db.sh and
docs/disaster-recovery.md in the footballhome repo.
EOF

# ── 2. Blob tables, write-once per key ──────────────────────────────────
budget=$((BLOB_BUDGET_MB * 1000000))
pushes=0
while :; do
    STEP="blob export"
    written=0; pending=0
    for bt in "${BLOB_TABLES[@]}"; do
        tbl=${bt%%:*}; key=${bt##*:}
        dir="$OFFSITE/blobs/$tbl"; mkdir -p "$dir"
        # key|fingerprint (row count + md5 over every row's content)
        # (a failed query must stop here: an empty list would delete every blob folder)
        listing=$(echo "SELECT $key, count(*) || '-' || md5(string_agg(md5(t::text), ',' ORDER BY md5(t::text)))
                          FROM $tbl t GROUP BY $key ORDER BY $key;" | psql_q)
        mapfile -t rows <<< "$listing"
        [ -n "$listing" ] || rows=()
        declare -A live=()
        for r in "${rows[@]}"; do
            k=${r%%|*}; fp=${r#*|}; live[$k]=1
            [ -f "$dir/$k/FINGERPRINT" ] && [ "$(cat "$dir/$k/FINGERPRINT")" = "$fp" ] && continue
            if [ "$written" -ge "$budget" ]; then pending=$((pending + 1)); continue; fi
            tmp="$dir/.tmp-$k"; rm -rf "$tmp"; mkdir -p "$tmp"
            echo "COPY (SELECT * FROM $tbl WHERE $key = $k) TO STDOUT WITH (FORMAT binary);" | psql_q \
                | age -R "$RECIPIENT_FILE" > "$tmp/rows.copy.age"
            written=$((written + $(stat -c %s "$tmp/rows.copy.age")))
            ( cd "$tmp" && split -b "$PART_SIZE" -d -a 2 rows.copy.age rows.copy.age.part- \
                && rm rows.copy.age && sha256sum rows.copy.age.part-* > SHA256SUMS )
            echo "$fp" > "$tmp/FINGERPRINT"
            rm -rf "$dir/$k"; mv "$tmp" "$dir/$k"
        done
        # keys deleted from the table leave the backup too
        for d in "$dir"/*/; do
            [ -d "$d" ] || continue; k=$(basename "$d")
            [ -n "${live[$k]:-}" ] || rm -rf "$d"
        done
        unset live
    done
    echo "Blobs: $((written / 1000000)) MB new, $pending key(s) still to go"

    label="daily"; [ "$BLOBS_ONLY" = 1 ] && label="blobs"
    [ "$pushes" -gt 0 ] && label="blobs $((pushes + 1))"
    push_tree "$label"
    pushes=$((pushes + 1))
    [ "$pending" -eq 0 ] && break
    if [ "$pushes" -ge "$BLOB_MAX_PUSHES" ]; then
        echo "Blob catch-up paused after $pushes pushes; $pending key(s) go in the next run."
        break
    fi
done

trap - EXIT
beat true
echo "Off-site backup $STAMP done"
