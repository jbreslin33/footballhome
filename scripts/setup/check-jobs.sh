#!/bin/bash
# scripts/setup/check-jobs.sh — is every scheduled job in the repo actually on, on THIS server?
#
# Owner 12/04: "will this timer be added on server rebuild? … we added a lot of one off stuff".  Compares
# systemd/*.timer|*.path (system) and systemd/user/*.timer (jbreslin's user timers) with what systemd has
# enabled here, and lists crontab lines (jobs should be timers in git, not crontabs that die with the box).
# Read-only; no sudo.  Exit 1 if anything is missing — fix with: ./setup.sh --only jobs (gcal-*: --only gcal)
cd "$(dirname "$0")/../.." || exit 1
bad=0
for f in systemd/*.timer systemd/*.path; do
  [ -e "$f" ] || continue
  u=$(basename "$f")
  if [ "$(systemctl is-enabled "$u" 2>/dev/null)" = enabled ]; then
    if [ -f "/etc/systemd/system/$u" ] && ! cmp -s "$f" "/etc/systemd/system/$u"; then
      echo "~ $u  enabled, but the installed copy differs from git (re-run setup-jobs)"
    else
      echo "✓ $u"
    fi
  else
    echo "✗ $u  NOT enabled"; bad=1
  fi
done
for f in systemd/user/*.timer; do
  [ -e "$f" ] || continue
  u=$(basename "$f")
  if [ "$(systemctl --user is-enabled "$u" 2>/dev/null)" = enabled ]; then echo "✓ $u (user)"; else echo "✗ $u (user) NOT enabled"; bad=1; fi
done
c=$(crontab -l 2>/dev/null | grep -v '^\s*#' | grep -v '^\s*$')
[ -n "$c" ] && { echo "⚠ crontab lines (lost on rebuild unless moved to systemd/):"; echo "$c"; }
exit $bad
