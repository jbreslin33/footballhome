#!/bin/bash
# scripts/setup/setup-sudoers.sh — passwordless podman for the deploy user.
#
# The nightly off-site backup (scripts/backup-offsite.sh as jbreslin),
# scripts that read the DB, and every by-hand deploy run `sudo -n podman` /
# `sudo podman-compose`.  On this box that rule lived in a hand-written
# /etc/sudoers.d file no setup step made (audit 2026-12-01).
# Same rule, written here: podman + podman-compose, no password.
set -e
source "$(dirname "$0")/_lib.sh"
[ "$OS_TYPE" = "Linux" ] || exit 0

FH_USER="${SUDO_USER:-$USER}"; [ "$FH_USER" = root ] && FH_USER=jbreslin
PODMAN=$(command -v podman || echo /usr/bin/podman)
COMPOSE=$(command -v podman-compose || echo /usr/bin/podman-compose)
FILE=/etc/sudoers.d/footballhome-deploy
TMP=$(mktemp)
cat > "$TMP" <<RULES
# Football Home deploy user: rootful podman without a password
# (written by scripts/setup/setup-sudoers.sh)
$FH_USER ALL=(root) NOPASSWD: $PODMAN, $COMPOSE
RULES
if sudo visudo -cf "$TMP" > /dev/null; then
  sudo install -m 0440 -o root -g root "$TMP" "$FILE"
  print_success "sudoers: $FH_USER may run podman/podman-compose without a password ($FILE)"
else
  print_error "sudoers: rule failed visudo check — not installed"; rm -f "$TMP"; exit 1
fi
rm -f "$TMP"
