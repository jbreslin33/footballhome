#!/bin/bash
# Seal the secret FILES that aren't in env into fh-secrets.tar.age (committed),
# so a fresh server gets them back from setup.sh's age step.  Rebuild audit
# 2026-12-01: these existed only on this disk.
#
#   config/*.p12, config/*.pem                 LeagueApps API keys
#   ~/fh-android/fh-texter.keystore            Android app signing key
#   ~/fh-android/keystore.properties           its passwords
#   scraper WireGuard conf → ~/scrape-vpn.conf   APSL scraping VPN (setup-vpn.sh imports it)
#
# Run in a real terminal (age asks for the passphrase twice — the same one
# as env.age):
#   bash scripts/seal-secrets.sh
# Then commit fh-secrets.tar.age + fh-secrets.manifest.  Re-run after changing any of these files.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/.." && pwd)
STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/repo/config" "$STAGE/home/fh-android"
cp -p "$REPO"/config/*.p12 "$REPO"/config/*.pem "$STAGE/repo/config/"
for f in fh-texter.keystore keystore.properties; do
  [ -f "$HOME/fh-android/$f" ] && cp -p "$HOME/fh-android/$f" "$STAGE/home/fh-android/"
done
# The APSL scraper's WireGuard conf (provider account file; root-only at /etc/wireguard, user copy
# staged by scrape-vpn.sh).  Unpacks to ~/scrape-vpn.conf, where setup-vpn.sh looks for it (12/04 rebuild
# audit: it existed only on this disk).
WG="$HOME/.cache/footballhome/wireguard/scrape-vpn.conf"
[ -f "$WG" ] && cp -p "$WG" "$STAGE/home/scrape-vpn.conf"
tar -C "$STAGE" -cf "$STAGE/fh-secrets.tar" repo home
echo "Sealing: $(tar -tf "$STAGE/fh-secrets.tar" | grep -v '/$' | tr '\n' ' ')"
age -p -o "$REPO/fh-secrets.tar.age" "$STAGE/fh-secrets.tar"
# What is inside, names only (committed): scripts/setup/check.sh compares it with what should be sealed.
tar -tf "$STAGE/fh-secrets.tar" | grep -v '/$' | sort > "$REPO/fh-secrets.manifest"
echo "Wrote fh-secrets.tar.age — commit it:  git add fh-secrets.tar.age fh-secrets.manifest && git commit -m 'Seal secret files'"
