# Disaster recovery — start Football Home on a new server

Owner 2026-11-19: "we need backups so we can start on new server if needed
if this one crashes".

## What lives where

| Piece | Off-site copy | Kept up to date by |
|---|---|---|
| Code, migrations, frontend | GitHub `jbreslin33/footballhome` | `git-sync-push.timer` (user timer, every 10 min) — pushes `main` |
| Secrets (`env`, scrape VPN, APSL login) | `env.age`, `scrape-vpn.conf.age`, `apsl-credentials.conf.age` in that repo | by hand: `age -p -o env.age env` after editing `env` |
| Database (everything: people, payments, events, uploaded files, logos …) | GitHub `jbreslin33/footballhome-backups` — `daily/<date>/` last 3, `weekly/<date>/` last 4, plus `blobs/<table>/<key>/` for the write-once tables (coaching-book pages, official roster PDFs), each uploaded once | `backup-db.timer` (root, 3am) → `scripts/backup-db.sh` → `scripts/backup-offsite.sh`; red on the sync line (Members/Tuition/Payments/Finances) if it fails or stops |

You need **two secrets that are not on any server** — keep both in your
password manager:

1. the **age passphrase** for `env.age` (and the other `.age` config files);
2. the **database backup key** — the whole file
   `~/.config/footballhome/backup-age-key.txt` on the old server (starts
   `# created:`, has a line `AGE-SECRET-KEY-1…`).  Without it the database
   backups cannot be opened.  Its public half is
   `scripts/backup-age-recipient.txt` (safe to share).

## Start on a new server

```bash
# 1. Code
sudo mkdir -p /srv/footballhome && sudo chown $USER /srv/footballhome
git clone https://github.com/jbreslin33/footballhome /srv/footballhome
cd /srv/footballhome

# 2. Packages, podman, nginx, secrets — prompts for the age passphrase
./setup.sh                      # unattended: AGE_PASSPHRASE='…' ./setup.sh

# 3. Containers (empty database)
make up

# 4. Database — newest daily backup + the blob tables
# backup key from the password manager → ~/.config/footballhome/backup-age-key.txt (chmod 600)
mkdir -p ~/.config/footballhome && chmod 700 ~/.config/footballhome
bash scripts/restore-db.sh          # asks before overwriting; YES=1 to skip the question

# 5. Backend build + any migrations newer than the backup
make builder-up && make deploy
make migrate

# 6. Timers (DB backup, gcal sync, …) — systemd/*.service|timer
sudo cp systemd/*.service systemd/*.timer systemd/*.path /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now backup-db.timer gcal-sync.timer casa-insta-scores.timer \
  refresh-instagram-token.timer pyramid-chrome-sync.timer gcal-refresh.path
mkdir -p ~/.config/systemd/user
ln -sf /srv/footballhome/systemd/user/git-sync-push.{service,timer} ~/.config/systemd/user/
systemctl --user daemon-reload && systemctl --user enable --now git-sync-push.timer
loginctl enable-linger $USER

```

Then: point DNS (GoDaddy) at the new IP (see the home-hosting notes), get
certificates (`LE_EMAIL=… ./setup.sh --only nginx`), and open the site.
GitHub credentials for the pushes: `git config --global credential.helper store`
and one `git push` with a personal access token.

## Check the backups are working

```bash
journalctl -u backup-db -n 20 --no-pager      # last night: "Off-site backup <date> done"
systemctl --user list-timers | grep git-sync  # code push timer is on
journalctl --user -u git-sync-push -n 5       # "pushed N commit(s)" / DIVERGED
```

Restore test (2026-11-19): a backup was restored into a scratch database
on the old server and its row counts matched production.

## History

- 2026-12-01: off-site copies had stopped on 11/24 (GitHub HTTP 500 on
  the push) and from 11/27 every run hit the unit's 600 s timeout (the
  coaching-books library made each dump ~2 GB).  Rewritten: blob tables go
  up once per key, the nightly dump leaves their data out, the unit allows
  an hour, and the job beats `backup_offsite` on the sync line (mig 5225).
  Restore is one script, `scripts/restore-db.sh`.

- Until 2026-10: the plain `.sql` dump was committed to the backups repo.
  It passed GitHub's 100 MB file limit in early October and every push
  failed silently; the last good off-site copy was 2026-09-30.  That repo
  was **public** — the encrypted rewrite (2026-11-19) replaced its history.
