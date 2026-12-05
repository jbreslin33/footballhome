#!/bin/bash
# One deployer at a time on the shared /srv/footballhome checkout.
#
#   scripts/deploy-lock.sh "<what>" <command...>
#
# Takes .deploy.lock (kernel flock — released automatically if the
# process dies, so it can never go stale), writes "who / what / since"
# into it, runs the command, and clears the line when done. If someone
# else holds it, prints their line and exits 1 without running anything.
#
# Used by make deploy / deploy-clean / restart-backend / migrate. Anything
# you run BY HAND that restarts the backend or applies migrations should
# go through it too:  scripts/deploy-lock.sh "hand restart" podman ...
#
# `make deploy-status` shows who (if anyone) is deploying.
set -uo pipefail

LOCK="$(cd "$(dirname "$0")/.." && pwd)/.deploy.lock"
who="${SUDO_USER:-${USER:-$(id -un)}}"

if [ "${1:-}" = "--status" ]; then
  line="$(cat "$LOCK" 2>/dev/null)"
  if [ -n "$line" ] && ! flock -n "$LOCK" true 2>/dev/null; then
    echo "🔒 $line"
  else
    echo "🔓 nobody is deploying"
  fi
  exit 0
fi

what="$1"; shift

# Nested call (make deploy → restart-backend): we already hold it.
if [ "${FH_DEPLOY_LOCK_HELD:-}" = "1" ]; then
  exec "$@"
fi

[ -e "$LOCK" ] || { ( umask 002; : > "$LOCK" ); chgrp footballhome "$LOCK" 2>/dev/null; }
chmod 664 "$LOCK" 2>/dev/null || true

exec 9<>"$LOCK" || { echo "✗ cannot open $LOCK"; exit 1; }
if ! flock -n 9; then
  echo "🔒 DEPLOY BLOCKED — $(cat "$LOCK" 2>/dev/null || echo 'someone else is deploying')"
  echo "   Wait for them to finish (make deploy-status), then run it again."
  exit 1
fi

printf '%s running %s since %s (pid %s)\n' "$who" "$what" "$(date '+%a %b %-d %H:%M')" "$$" > "$LOCK"
trap ': > "$LOCK"' EXIT

FH_DEPLOY_LOCK_HELD=1 "$@"
