#!/bin/bash
# scripts/setup/setup-jobs.sh — install scheduled-maintenance systemd timers
#
# Installs (or reinstalls) systemd/backup-db.{service,timer} +
# systemd/refresh-instagram-token.{service,timer} into
# /etc/systemd/system/ and enables both timers. Idempotent — safe to
# re-run after editing any unit file.
#
# These replaced two plain `crontab -e` entries (2026-08-16) that had
# no matching setup step, so they were silently lost on every rebuild.
# One of them — backup-db — had also been silently FAILING for ~25
# days in place: it ran as the jbreslin user, but /srv/footballhome/
# backups is root:footballhome with no group-write bit, and the
# script's plain `podman exec` doesn't reach the rootful podman socket
# without sudo. Root couldn't write a log saying so because it never
# got that far. Fixed by running backup-db as root (see
# systemd/backup-db.service) instead of patching around both gaps.
#
#   * backup-db              — daily 3am DB dump + rotation + git push
#   * refresh-instagram-token — 1st/20th 3:30am IG long-lived token refresh
#   * casa-insta-scores      — CASA scores off club Instagram pages (mig 749):
#                              Sun 6pm + 11:59pm, Mon 6am, noon Mon–Sat
#   * pyramid-chrome-sync    — #apsl browser-only pyramid tables, Mon/Tue 6am
#   * proposal-pdf           — public proposal PDFs, every minute (was a
#                              hand-added crontab line until 2026-12-01)
#   * auto-game-posts       — 📸 game posts to Instagram on their own, every 10 min
#                              (migs 5352/5356; renders the public card, no login)
#   * …and any other systemd/*.timer added later (installed by glob below)
#   * git-sync-push (USER timer, jbreslin, + linger) — pushes main to GitHub
#                              every 10 min (was a by-hand install)
#
# backup-db then runs scripts/backup-offsite.sh: encrypted dump pushed to
# the jbreslin33/footballhome-backups GitHub repo (needs jbreslin's stored
# git credential — ~/.git-credentials via `git config credential.helper
# store`). (The old /srv/footballhome-backups clone is unused since 11/19.)
#
# Prereqs (setup.sh handles these earlier in the run):
#   * setup-podman.sh — footballhome_db running
#   * setup-age.sh    — env decrypted (refresh-instagram-token needs it)
#
# After this step, verify with:
#   sudo systemctl status backup-db.timer refresh-instagram-token.timer
#   sudo systemctl list-timers | grep -E 'backup-db|refresh-instagram'
#   sudo journalctl -u backup-db.service --since '1 day ago'
#
# Linux-only — this step is a no-op on macOS.

set -e
source "$(dirname "$0")/_lib.sh"
REPO_ROOT="$(setup_repo_root)"

if [ "$OS_TYPE" != "Linux" ]; then
  print_status "setup-jobs: skipping on $OS_TYPE (systemd not available)"
  exit 0
fi

if ! command -v systemctl &> /dev/null; then
  print_warning "setup-jobs: systemctl not found — skipping timer install"
  exit 0
fi

SRC="$REPO_ROOT/systemd"
# EVERY timer in systemd/ (owner 12/04 "will this timer be added on server rebuild? … we added a lot of
# one off stuff"): no hand list to forget — a new systemd/<name>.timer + .service is installed here on the
# next rebuild just by being in git.  gcal-* are setup-gcal.sh's (they need its OAuth step first).
# Check this server against the repo any time: scripts/setup/check-jobs.sh
UNITS=()
for t in "$SRC"/*.timer; do
  u=$(basename "$t" .timer)
  case "$u" in gcal-*) continue ;; esac
  UNITS+=("$u")
done
for u in "${UNITS[@]}"; do for f in "$u.service" "$u.timer"; do
  if [ ! -f "$SRC/$f" ]; then
    print_error "setup-jobs: $f missing in $SRC"
    exit 1
  fi
done; done

# The off-site repo (~jbreslin/footballhome-backups-offsite) is created by
# scripts/backup-offsite.sh itself on its first run; it needs only
# jbreslin's stored GitHub credential (~/.git-credentials) and the backup
# key's public half (scripts/backup-age-recipient.txt, in git).
if ! sudo -u jbreslin -H git ls-remote https://github.com/jbreslin33/footballhome-backups.git &> /dev/null; then
  print_warning "setup-jobs: jbreslin can't reach jbreslin33/footballhome-backups (stored git"
  print_warning "  credential not set up yet?) — the nightly off-site push will fail (and show"
  print_warning "  red on the sync line) until it is."
fi

for u in "${UNITS[@]}"; do
  print_status "Installing $u.service + $u.timer..."
  sudo install -m 0644 "$SRC/$u.service" "/etc/systemd/system/$u.service"
  sudo install -m 0644 "$SRC/$u.timer"   "/etc/systemd/system/$u.timer"
done

print_status "Reloading systemd..."
sudo systemctl daemon-reload
for u in "${UNITS[@]}"; do
  print_status "Enabling + starting $u.timer..."
  sudo systemctl enable --now "$u.timer"
done

# proposal-pdf used to be a crontab line; drop it so it doesn't run twice.
OWNER_USER="${SUDO_USER:-jbreslin}"
if sudo -u "$OWNER_USER" crontab -l 2>/dev/null | grep -q 'proposal-pdf.sh'; then
  print_status "Removing the old proposal-pdf crontab line (now a timer)..."
  sudo -u "$OWNER_USER" crontab -l | grep -v 'proposal-pdf.sh' | sudo -u "$OWNER_USER" crontab -
fi

# git-sync-push: a USER timer (jbreslin's GitHub credential), so linger
# keeps it running while nobody is logged in.
print_status "Installing git-sync-push user timer for $OWNER_USER (+ linger)..."
sudo loginctl enable-linger "$OWNER_USER"
OWNER_HOME=$(getent passwd "$OWNER_USER" | cut -d: -f6)
sudo -u "$OWNER_USER" mkdir -p "$OWNER_HOME/.config/systemd/user"
# Every systemd/user/* unit: git-sync-push; papers-crop (.path + backstop .timer, 12/05 — Lighthouse in the
# Papers clips as the phone's pages land).
USER_UNITS=()
for f in "$SRC"/user/*.service "$SRC"/user/*.timer "$SRC"/user/*.path; do
  [ -e "$f" ] || continue
  sudo -u "$OWNER_USER" ln -sf "$f" "$OWNER_HOME/.config/systemd/user/$(basename "$f")"
  case "$f" in *.timer|*.path) USER_UNITS+=("$(basename "$f")") ;; esac
done
OWNER_UID=$(id -u "$OWNER_USER")
sudo -u "$OWNER_USER" XDG_RUNTIME_DIR="/run/user/$OWNER_UID" systemctl --user daemon-reload \
  && sudo -u "$OWNER_USER" XDG_RUNTIME_DIR="/run/user/$OWNER_UID" systemctl --user enable --now "${USER_UNITS[@]}" \
  || print_warning "setup-jobs: couldn't reach $OWNER_USER's user systemd — log in as $OWNER_USER once and re-run this step"

print_success "Timers installed: ${UNITS[*]} + ${USER_UNITS[*]} (user)."
print_status  "Verify: systemctl list-timers; systemctl --user list-timers"
print_status  "Logs:   sudo journalctl -u backup-db.service --since '1 day ago'"
print_status  ""
