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
#   3. On GitHub each day is its own branch (daily/<date>, weekly/<date>),
#      the blob folders are branch blobs, main holds the README.  No single
#      push carries more than $PUSH_BUDGET_MB of new files and nothing
#      already there is sent again (publish below, and why).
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
BLOB_BUDGET_MB=${BLOB_BUDGET_MB:-2000}  # blob bytes exported per round (each round fingerprints the whole table)
BLOB_MAX_PUSHES=${BLOB_MAX_PUSHES:-20}
PUSH_BUDGET_MB=${PUSH_BUDGET_MB:-150}   # most new bytes in any ONE git push (publish)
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

# Runs as the owner (his git identity + GitHub credential), inside the repo dir.
#
# HOW it reaches GitHub (rewritten 12/05).  Until then every push was ONE
# parentless commit of the whole tree, force-pushed to main.  git only leaves
# out what the receiving side already has when the new commit has a PARENT
# there; a parentless commit is sent whole.  So every night re-sent the
# entire repo, and on 12/01 that passed GitHub's 2 GiB-per-push limit: HTTP
# 500 every night from 12/02, nothing new off-site for four nights, while the
# log blamed "big pushes".  Now:
#   branch daily/<date>, weekly/<date>   one day's dump each; deleting the
#                                        branch is the rotation
#   branch blobs                         the write-once blob folders
#   branch main                          README only
# Inside a branch every commit is a child of the one before, and no commit
# adds more than $budget bytes, so a push carries only its own new files.  A
# run that dies part-way has still delivered every push before it; the next
# run goes on from what GitHub holds.  A day's SHA256SUMS goes up in its last
# push: restore-db.sh takes the newest day whose SHA256SUMS checks out.
publish() {  # publish <stamp> <budget bytes>
    set -euo pipefail
    local stamp=$1 budget=$2 full
    local -A remote=()
    local ref sha
    while read -r sha ref; do remote[${ref#refs/heads/}]=$sha; done < <(git ls-remote --heads origin)
    git add -A
    full=$(git write-tree)

    commit_push() {  # commit_push <branch> <tree> <parent or ""> <message>  → sets TIP
        local c try
        if [ -n "$3" ]; then
            c=$(git -c user.name='Football Home backup' -c user.email='backup@footballhome.org' commit-tree "$2" -p "$3" -m "$4" < /dev/null)
        else
            c=$(git -c user.name='Football Home backup' -c user.email='backup@footballhome.org' commit-tree "$2" -m "$4" < /dev/null)
        fi
        for try in 1 2 3; do
            if git push -q --force origin "$c:refs/heads/$1"; then
                git update-ref "refs/remotes/origin/$1" "$c"; TIP=$c; return 0
            fi
            echo "push try $try failed ($1: $4)" >&2; sleep $((try * 30))
        done
        return 1
    }

    # branch := exactly the files under <prefix> in the working tree
    push_branch() {  # push_branch <branch> <prefix> [<commit to hang a NEW branch on: its files are on GitHub already>]
        local branch=$1 prefix=$2 base="" mode type osha path size batch=0 n=0 sent=0 line
        local -A have=()
        local -a pending=()
        # what GitHub has for this branch counts only if we hold that commit too
        if [ -n "${remote[$branch]:-}" ] && git cat-file -e "${remote[$branch]}^{commit}" 2> /dev/null; then base=${remote[$branch]}
        elif [ -n "${3:-}" ]; then base=$3; fi
        if [ -n "$base" ]; then
            while read -r mode type osha path; do have[$osha]=1; done < <(git ls-tree -r "$base")
        fi
        export GIT_INDEX_FILE="$PWD/.git/publish-index"
        rm -f "$GIT_INDEX_FILE"; git read-tree --empty
        while IFS= read -r line; do
            read -r mode type osha path <<< "$line"
            if [ -n "${have[$osha]:-}" ]; then git update-index --add --cacheinfo "$mode,$osha,$path"
            else pending+=("$line"); fi
        done < <(git ls-tree -r "$full" -- "$prefix" | { grep -v 'SHA256SUMS$' || true; }
                 git ls-tree -r "$full" -- "$prefix" | { grep 'SHA256SUMS$' || true; })
        TIP=$base
        for line in "${pending[@]}"; do
            read -r mode type osha path <<< "$line"
            size=$(git cat-file -s "$osha")
            if [ "$batch" -gt 0 ] && [ $((batch + size)) -gt "$budget" ]; then
                n=$((n + 1))
                commit_push "$branch" "$(git write-tree)" "$TIP" "backup $stamp part $n" || { rm -f "$GIT_INDEX_FILE"; unset GIT_INDEX_FILE; return 1; }
                sent=$((sent + batch)); batch=0
            fi
            git update-index --add --cacheinfo "$mode,$osha,$path"
            batch=$((batch + size))
        done
        local tree; tree=$(git write-tree)
        rm -f "$GIT_INDEX_FILE"; unset GIT_INDEX_FILE
        # last push: the rest + anything deleted; skipped when GitHub's branch is this tree already
        if [ -z "${remote[$branch]:-}" ] || [ "$TIP" != "${remote[$branch]}" ] || [ "$(git rev-parse "$TIP^{tree}")" != "$tree" ]; then
            commit_push "$branch" "$tree" "$TIP" "backup $stamp" || return 1
            sent=$((sent + batch))
            echo "  $branch: $((sent / 1000000)) MB new in $((n + 1)) push(es)"
        fi
        remote[$branch]=$TIP
    }

    local d newest=""
    local -a days=()
    mapfile -t days < <(ls -1 daily 2> /dev/null | sort -r)
    [ ${#days[@]} -gt 0 ] && newest=${days[0]}
    # newest day first, then the blobs, then the older days and the weeklies
    [ -n "$newest" ] && push_branch "daily/$newest" "daily/$newest/"
    [ -d blobs ] && push_branch blobs blobs/
    for d in "${days[@]:1}"; do push_branch "daily/$d" "daily/$d/"; done
    for d in $(ls -1 weekly 2> /dev/null | sort -r); do
        # a weekly is that Sunday's daily: hung on the daily's commit, its files are not sent twice
        push_branch "weekly/$d" "weekly/$d/" "${remote[daily/$d]:-}"
    done
    # rotation: a day that is gone here goes from GitHub
    for ref in "${!remote[@]}"; do
        case "$ref" in
            daily/*|weekly/*) [ -d "$ref" ] || { git push -q origin ":refs/heads/$ref" && git update-ref -d "refs/remotes/origin/$ref" && echo "  rotated out $ref"; } ;;
        esac
    done
    # main: the README only (the old whole-tree main goes with this push)
    local readme
    export GIT_INDEX_FILE="$PWD/.git/publish-index"; rm -f "$GIT_INDEX_FILE"; git read-tree --empty
    git update-index --add --cacheinfo "100644,$(git rev-parse "$full:README.md"),README.md"
    readme=$(git write-tree); rm -f "$GIT_INDEX_FILE"; unset GIT_INDEX_FILE
    if [ -z "${remote[main]:-}" ] || ! git cat-file -e "${remote[main]}^{commit}" 2> /dev/null \
       || [ "$(git rev-parse "${remote[main]}^{tree}")" != "$readme" ]; then
        commit_push main "$readme" "" "Football Home backups (see README)" || return 1
    fi
    git symbolic-ref HEAD refs/heads/main
    git update-ref refs/heads/main "$(git rev-parse refs/remotes/origin/main)"
    git reflog expire --expire=now --all && git gc -q --prune=now
}

push_tree() {  # push_tree <label>
    STEP="git push ($1)"
    fix_owner
    if as_owner "$(declare -f publish); cd '$OFFSITE' && publish '$STAMP' $((PUSH_BUDGET_MB * 1000000))"; then
        echo "Pushed ($1) → $REMOTE"
        return 0
    fi
    echo "A push failed 3 times; every push before it is on GitHub, the rest goes next run" >&2
    return 1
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
    # Database-level settings (ALTER DATABASE … SET, e.g. jit = off from mig 1458) are not in a dump of
    # one database; restore-db.sh applies this file to the database it restores (@DB@ = its name).
    echo "SELECT 'ALTER DATABASE @DB@ SET ' || split_part(c, '=', 1) || ' = ' || quote_literal(substr(c, strpos(c, '=') + 1)) || ';'
            FROM pg_db_role_setting s JOIN pg_database d ON d.oid = s.setdatabase, unnest(s.setconfig) c
           WHERE d.datname = current_database() AND s.setrole = 0;" | psql_q > "$TMP/db-settings.sql"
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

Branches, not folders of one branch:

- daily/<YYYYMMDD> (last $DAILY_KEEP) and weekly/<YYYYMMDD> (Sundays, last $WEEKLY_KEEP):
  pg_dump -Fc of the whole database except the data of the write-once blob
  tables, encrypted with age, split into 45 MB parts, under daily/<date>/.
  A day is complete when its SHA256SUMS is there and checks out.
- blobs: those tables' rows, one key per folder under blobs/<table>/<key>/
  (COPY binary, age-encrypted, split), uploaded once.
- main: this README.

Only the owner's age private key opens them.
Restore / start a new server: scripts/restore-db.sh and docs/RUNBOOK.md in
the footballhome repo.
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
