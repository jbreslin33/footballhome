#!/bin/bash
# scripts/setup/setup-sudoers.sh — passwordless podman for the deploy user.
#
# The nightly off-site backup (scripts/backup-offsite.sh as jbreslin),
# scripts that read the DB, and every by-hand deploy run `sudo -n podman` /
# `sudo podman-compose`.  On this box that rule lived in a hand-written
# /etc/sudoers.d file no setup step made (audit 2026-12-01).
# Same rule, written here: podman + podman-compose, no password; + the scraper VPN's
# conf read (scripts/scrape-vpn.sh — also hand-written until 12/04).
set -e
source "$(dirname "$0")/_lib.sh"
[ "$OS_TYPE" = "Linux" ] || exit 0

FH_USER="${SUDO_USER:-$USER}"; [ "$FH_USER" = root ] && FH_USER=jbreslin
PODMAN=$(command -v podman || echo /usr/bin/podman)
COMPOSE=$(command -v podman-compose || echo /usr/bin/podman-compose)
FILE=/etc/sudoers.d/footballhome-deploy
TMP=$(mktemp)
cat > "$TMP" <<RULES
# Football Home deployers — group footballhome (setup-base: jbreslin, lbreslin): rootful podman
# without a password (written by scripts/setup/setup-sudoers.sh)
%footballhome ALL=(root) NOPASSWD: $PODMAN, $COMPOSE
# The APSL scraper's VPN (scripts/scrape-vpn.sh) stages the root-only WireGuard conf into
# ~/.cache/footballhome/wireguard for the container.  Was a hand-written rule until 12/04.
%footballhome ALL=(root) NOPASSWD: /usr/bin/test -r /etc/wireguard/scrape-vpn.conf, /usr/bin/cat /etc/wireguard/scrape-vpn.conf, /usr/bin/test /etc/wireguard/scrape-vpn.conf -nt *
RULES
if sudo visudo -cf "$TMP" > /dev/null; then
  sudo install -m 0440 -o root -g root "$TMP" "$FILE"
  print_success "sudoers: group footballhome ($(getent group footballhome | cut -d: -f4)) may run podman/podman-compose without a password ($FILE)"
else
  print_error "sudoers: rule failed visudo check — not installed"; rm -f "$TMP"; exit 1
fi
rm -f "$TMP"

# The hand-written files this replaced (footballhome-scrape, footballhome-scrape-lbreslin: podman +
# "cat /etc/wireguard/*", a wildcard that reads any file as root): once our rules are in, drop any
# OTHER sudoers.d file carrying that wildcard rule.
# (the glob must expand as root — /etc/sudoers.d isn't readable by the deploy user)
for f in $(sudo sh -c "grep -lF '/etc/wireguard/*' /etc/sudoers.d/* 2>/dev/null"); do
  [ "$f" = "$FILE" ] && continue
  print_status "sudoers: removing the old hand-written rule file $f (now in $FILE)"
  sudo cp -p "$f" "/root/$(basename "$f").sudoers-bak" && sudo rm -f "$f"
done
