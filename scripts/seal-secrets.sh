#!/bin/bash
# Seal the secret FILES that aren't in env into fh-secrets.tar.age (committed),
# so a fresh server gets them back from setup.sh's age step.  Rebuild audit
# 2026-12-01: these existed only on this disk.
#
#   config/*.p12, config/*.pem                 LeagueApps API keys
#   ~/fh-android/fh-texter.keystore            Android app signing key
#   ~/fh-android/keystore.properties           its passwords
#
# Run in a real terminal (age asks for the passphrase twice — the same one
# as env.age):
#   bash scripts/seal-secrets.sh
# Then commit fh-secrets.tar.age.  Re-run after changing any of these files.
set -euo pipefail
REPO=$(cd "$(dirname "$0")/.." && pwd)
STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/repo/config" "$STAGE/home/fh-android"
cp -p "$REPO"/config/*.p12 "$REPO"/config/*.pem "$STAGE/repo/config/"
for f in fh-texter.keystore keystore.properties; do
  [ -f "$HOME/fh-android/$f" ] && cp -p "$HOME/fh-android/$f" "$STAGE/home/fh-android/"
done
tar -C "$STAGE" -cf "$STAGE/fh-secrets.tar" repo home
echo "Sealing: $(tar -tf "$STAGE/fh-secrets.tar" | grep -v '/$' | tr '\n' ' ')"
age -p -o "$REPO/fh-secrets.tar.age" "$STAGE/fh-secrets.tar"
echo "Wrote fh-secrets.tar.age — commit it:  git add fh-secrets.tar.age && git commit -m 'Seal secret files'"
