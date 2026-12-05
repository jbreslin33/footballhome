#!/usr/bin/env bash
# Laptop → server hop for the Lighthouse page downloads (owner 12/02 "why can't we send it right to server").
# Newspapers.com's own Save as JPG lands each full page in ~/Downloads; this moves the finished ones (plus the
# lh_hits_*.json highlight files) to the server and deletes them from Downloads once they arrived intact.
# Runs from the laptop's crontab every 5 minutes; only works on the home network (server = 192.168.1.155).
#
#   one-time setup (laptop):  ssh-keygen -t ed25519 -N "" -f ~/.ssh/fh_sync   (skip if it exists)
#                             ssh-copy-id -i ~/.ssh/fh_sync.pub jbreslin@192.168.1.155
#   crontab -e  →  */5 * * * * bash ~/fh-laptop-sync.sh >> ~/fh-laptop-sync.log 2>&1
set -u
SERVER=jbreslin@192.168.1.155
DEST=/srv/footballhome/archive/newspapers-fullres/lighthouse/
SRC="$HOME/Downloads"
KEY="$HOME/.ssh/fh_sync"

# Only on the home network: a quick reachability check, quiet when away.
timeout 3 bash -c "</dev/tcp/192.168.1.155/22" 2>/dev/null || exit 0

shopt -s nullglob
files=()
for f in "$SRC"/*_[0-9][0-9][0-9][0-9]_[0-9][0-9]_[0-9][0-9]_*.jpg "$SRC"/lh_hits_*.json; do
  # skip files Chrome is still writing (changed in the last minute)
  [ -n "$(find "$f" -mmin +1 2>/dev/null)" ] && files+=("$f")
done
[ ${#files[@]} -eq 0 ] && exit 0

# --remove-source-files deletes each file from Downloads only after it was copied and verified
rsync -a --checksum --remove-source-files -e "ssh -i $KEY -o BatchMode=yes -o ConnectTimeout=5" \
  "${files[@]}" "$SERVER:$DEST" && echo "$(date '+%F %T') moved ${#files[@]} file(s)"
