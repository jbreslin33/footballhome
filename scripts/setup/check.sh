#!/bin/bash
# scripts/setup/check.sh — does THIS server match what setup.sh builds?  (owner 12/04: "we don't want to
# waste time after rebuild chasing bugs because we hacked stuff in … it should all be in setup.sh")
#
# Read-only, no password.  Run after a rebuild, after a setup.sh run, or any time something was done by
# hand.  ✓ = matches git, ~ = present but differs, ✗ = missing / not in git.  Exit 1 on any ✗.
# The rule this enforces: everything the box needs is a setup step in git, and setup.sh is safe to re-run.
cd "$(dirname "$0")/../.." || exit 1
bad=0
ok()   { echo "✓ $*"; }
warn() { echo "~ $*"; }
fail() { echo "✗ $*"; bad=1; }

echo "── Scheduled jobs (systemd/, setup-jobs + setup-gcal)"
bash scripts/setup/check-jobs.sh | sed 's/^/  /' || bad=1

echo "── Hand-installed user units (~/.config/systemd/user files that aren't links into git)"
found=0
for f in ~/.config/systemd/user/*; do
  [ -e "$f" ] || continue
  [ -d "$f" ] && continue
  case "$(readlink -f "$f")" in "$PWD"/systemd/*) continue ;; esac
  echo "  ✗ $(basename "$f") — not from git (move it into systemd/ + a setup step, or delete it)"; found=1; bad=1
done
[ $found = 0 ] && echo "  ✓ none"

echo "── Containers (docker-compose.yml + scraper + builder)"
running=$(sudo -n podman ps --format '{{.Names}}' 2>/dev/null)
if [ -z "$running" ]; then
  echo "  ~ can't list rootful containers without a password (sudoers step?)"
else
  for c in $(grep -o 'container_name: *[A-Za-z0-9_-]*' docker-compose.yml | awk '{print $2}') footballhome_scraper footballhome_builder; do
    if echo "$running" | grep -qx "$c"; then echo "  ✓ $c"; else echo "  ✗ $c not running"; bad=1; fi
  done
fi

echo "── Secrets sealed for a rebuild (setup-age unpacks only what is sealed)"
if [ env -nt env.age ]; then
  echo "  ✗ env changed after env.age was sealed — a rebuild gets old secrets.  Seal: age -p -o env.age env"; bad=1
else echo "  ✓ env.age"; fi
# Each secret file on this disk ↔ its name inside the sealed tar (fh-secrets.manifest, written by
# seal-secrets.sh): must be listed, and must not have changed since the seal.
stale=""
check_sealed() {   # <file on disk> <name in the tar>
  [ -f "$1" ] || return 0
  if [ ! -f fh-secrets.manifest ] || ! grep -qxF "$2" fh-secrets.manifest; then stale="$stale $(basename "$1")(not sealed)"
  elif [ "$1" -nt fh-secrets.tar.age ]; then stale="$stale $(basename "$1")(changed)"; fi
}
for f in config/*.p12 config/*.pem; do check_sealed "$f" "repo/$f"; done
check_sealed ~/fh-android/fh-texter.keystore   home/fh-android/fh-texter.keystore
check_sealed ~/fh-android/keystore.properties  home/fh-android/keystore.properties
# The scraper VPN conf has its own sealed copy (scrape-vpn.conf.age → setup-vpn imports it).
WG=~/.cache/footballhome/wireguard/scrape-vpn.conf
# (a day's slack: scrape-vpn.sh stages its copy minutes after the import that came with the seal)
[ -f "$WG" ] && [ $(( $(stat -c %Y "$WG") - $(stat -c %Y scrape-vpn.conf.age) )) -gt 86400 ] && stale="$stale scrape-vpn.conf(changed — age -p -o scrape-vpn.conf.age <conf>)"
if [ -n "$stale" ]; then echo "  ✗ fh-secrets.tar.age is missing:$stale — re-seal: bash scripts/seal-secrets.sh"; bad=1
else echo "  ✓ fh-secrets.tar.age"; fi
[ -s ~/.config/footballhome/backup-age-key.txt ] && echo "  ✓ backup key present (also keep it in the password manager)" \
  || { echo "  ✗ ~/.config/footballhome/backup-age-key.txt missing — a rebuild can't restore the DB"; bad=1; }

echo "── Passwordless sudo rules (setup-sudoers)"
rules=$(sudo -n -l 2>/dev/null)
for want in "NOPASSWD: /usr/bin/podman" "/usr/bin/cat /etc/wireguard/scrape-vpn.conf"; do
  if echo "$rules" | grep -qF "$want"; then echo "  ✓ $want"; else echo "  ✗ missing: $want — ./setup.sh --only sudoers"; bad=1; fi
done
if echo "$rules" | grep -qF "/etc/wireguard/*"; then
  echo "  ~ an old hand-written rule (/etc/wireguard/*) is still in /etc/sudoers.d — remove that file once setup-sudoers ran"
fi

echo "── nginx site (setup-nginx: config/nginx-footballhome.conf)"
E=/etc/nginx/sites-enabled/footballhome
if [ -L "$E" ] && cmp -s config/nginx-footballhome.conf "$E"; then echo "  ✓ live config = git"
elif [ -e "$E" ]; then echo "  ✗ live config is not git's (hand-made or edited) — ./setup.sh --only nginx (backs the old one up)"; bad=1
else echo "  ✗ $E missing — ./setup.sh --only nginx"; bad=1; fi

exit $bad
