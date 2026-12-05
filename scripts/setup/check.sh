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

# The database's only copy off this disk.  For four nights (12/02–12/05) every push died with GitHub's
# HTTP 500 and nothing here said so; a rebuild would have come back four days old.
echo "── Off-site database backup (scripts/backup-offsite.sh → GitHub)"
OFF=~/footballhome-backups-offsite
# GitHub holds each day as its own branch (daily/<date>), the blob folders as branch blobs (12/05).
newest_ref=$(git -C "$OFF" for-each-ref --sort=-refname --format='%(refname)' 'refs/remotes/origin/daily/*' 2>/dev/null | head -1)
if [ -d "$OFF/.git" ] && [ -n "$newest_ref" ] && last=$(git -C "$OFF" log -1 --format=%ct "$newest_ref" 2>/dev/null) && [ -n "$last" ]; then
  age_h=$(( ($(date +%s) - last) / 3600 ))
  newest=${newest_ref#refs/remotes/origin/}
  if ! git -C "$OFF" cat-file -e "$newest_ref:$newest/SHA256SUMS" 2>/dev/null; then echo "  ✗ $newest is on GitHub only in part (no SHA256SUMS yet) — bash scripts/backup-offsite.sh"; bad=1
  elif [ "$age_h" -gt 30 ]; then echo "  ✗ GitHub's newest copy is $age_h h old ($newest) — journalctl -u backup-db -n 40; by hand: bash scripts/backup-offsite.sh"; bad=1
  else echo "  ✓ on GitHub: $newest (pushed $age_h h ago)"; fi
  keys_live=$(sudo -n podman exec footballhome_db psql -U footballhome_user -d footballhome -Atc \
     "SELECT (SELECT count(DISTINCT book_id) FROM coaching_book_pages) + (SELECT count(DISTINCT match_id) FROM match_official_rosters)" 2>/dev/null)
  keys_up=$(git -C "$OFF" ls-tree -d --name-only refs/remotes/origin/blobs blobs/coaching_book_pages/ blobs/match_official_rosters/ 2>/dev/null | wc -l)
  if [ -n "$keys_live" ]; then
    if [ "$keys_up" -lt "$keys_live" ]; then echo "  ✗ blob tables: $keys_up of $keys_live books/roster PDFs on GitHub — bash scripts/backup-offsite.sh --blobs-only"; bad=1
    else echo "  ✓ blob tables: $keys_up of $keys_live on GitHub"; fi
  fi
else
  echo "  ✗ no off-site repo at $OFF (or never pushed) — bash scripts/backup-offsite.sh"; bad=1
fi
[ "$(systemctl is-failed backup-db.service 2>/dev/null)" = failed ] && { echo "  ✗ backup-db.service: last run FAILED — journalctl -u backup-db -n 40"; bad=1; }

echo "── Host settings a new install doesn't have (setup-base, setup-podman)"
tz=$(timedatectl show -p Timezone --value 2>/dev/null)
[ "$tz" = "${FH_TZ:-America/New_York}" ] && echo "  ✓ time zone $tz" || { echo "  ✗ time zone is '$tz' — timers are in club time: ./setup.sh --only base"; bad=1; }
for u in podman.socket podman-restart.service; do
  [ "$(systemctl is-enabled "$u" 2>/dev/null)" = enabled ] && echo "  ✓ $u" || { echo "  ✗ $u not enabled — ./setup.sh --only podman"; bad=1; }
done
command -v ffmpeg > /dev/null && echo "  ✓ ffmpeg" || echo "  ~ no ffmpeg on the host (badge/film scripts) — ./setup.sh --only base"
if pgrep -u "$(id -un)" -x 'tracker-miner-f|tracker-extract' > /dev/null ||[ "$(readlink ~/.config/systemd/user/tracker-miner-fs-3.service 2>/dev/null)" != /dev/null ]; then
  echo "  ✗ desktop file indexer (tracker) is on — it fights Postgres for the disk: ./setup.sh --only base"; bad=1
else echo "  ✓ desktop file indexer (tracker) off"; fi

# A rebuild is `git clone` + setup.sh, so server plumbing that is changed but
# not committed + pushed is lost on a rebuild (owner 12/04: "too many hacks").
echo "── Server plumbing committed? (a rebuild only gets what is in git)"
ops=$(git status --porcelain -- setup.sh scripts/setup scripts/*.sh systemd config docker-compose*.yml Makefile \
        backend/Dockerfile* database/migrations nginx 2>/dev/null)
if [ -n "$ops" ]; then echo "$ops" | sed 's/^/  ✗ uncommitted: /'; bad=1
else echo "  ✓ all committed"; fi
if [ -n "$(git log origin/main..main --oneline 2>/dev/null)" ]; then echo "  ✗ commits not pushed (git push origin main)"; bad=1; fi

echo "── Migrations (docs/RUNBOOK.md → Migrations)"
if [ -n "$running" ] && echo "$running" | grep -qx footballhome_db; then
  if out=$(./database/migrations/run-migrations.sh --status < /dev/null 2>&1); then echo "$out" | sed 's/^/  /'
  else echo "$out" | sed 's/^/  /'; echo "  ✗ stale migrations — make migrate would refuse; resolve each (RUNBOOK)"; bad=1; fi
else echo "  ~ db container not visible — skipped"; fi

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
