# Disaster recovery — start Football Home on a new server

Owner 2026-11-19: "we need backups so we can start on new server if needed
if this one crashes".

## What lives where

| Piece | Off-site copy | Kept up to date by |
|---|---|---|
| Code, migrations, frontend | GitHub `jbreslin33/footballhome` | `git-sync-push.timer` (user timer, every 10 min) — pushes `main` |
| Secrets (`env`, scrape VPN, APSL login, LeagueApps keys, Android signing key) | `env.age`, `scrape-vpn.conf.age`, `apsl-credentials.conf.age`, `fh-secrets.tar.age` (+ `fh-secrets.manifest`, names only) in that repo | by hand after changing one: `age -p -o env.age env`; `bash scripts/seal-secrets.sh` for the files. `scripts/setup/check.sh` shows ✗ when something changed since its seal |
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

This is the ONE place that says how to rebuild (owner 12/04: "do we have 1 and only 1 readme … to say
what to do to rebuild?").  `./setup.sh` does all of it — packages, sudo rules, secrets, podman, nginx,
the scraper VPN, every timer, the containers, the database restore and the migrations — and it is safe
to run again at any time on a live box (it never wipes or restores over data).  Anything the server
needs that is not a setup step is a bug: add it to `scripts/setup/` in the same change.

**Never `make rebuild` here** — it wipes the database and loads an empty schema.

```bash
# 1. The two secrets from the password manager (above):
#    the backup key → ~/.config/footballhome/backup-age-key.txt
mkdir -p ~/.config/footballhome && chmod 700 ~/.config/footballhome
nano ~/.config/footballhome/backup-age-key.txt && chmod 600 ~/.config/footballhome/backup-age-key.txt

# 2. Code
sudo mkdir -p /srv/footballhome && sudo chown $USER /srv/footballhome
git clone https://github.com/jbreslin33/footballhome /srv/footballhome
cd /srv/footballhome

# 3. Everything else — asks for the age passphrase (and sudo) once.  Restores the newest
#    off-site backup into the empty database, then migrates.  ~20–30 min.
./setup.sh                      # unattended: AGE_PASSPHRASE='…' ./setup.sh

# 4. Does this box match git?  Every line ✓ (a ✗ names the step to re-run)
bash scripts/setup/check.sh
```

Then:
- **DNS** (GoDaddy) → the new IP (home-hosting notes), and once it resolves get the certificates:
  `./setup.sh --only nginx` (LE_EMAIL comes from `env`).
- **GitHub pushes** (code timer + off-site backups): `git config --global credential.helper store`
  and one `git push` with a personal access token.
- **lbreslin**: an account in group `footballhome` (setup-base makes the group; `sudo usermod -aG
  footballhome lbreslin`) — the sudo rules are per group.

Re-run any one step: `./setup.sh --only <step>` (base sudoers age podman node chrome env scraper
vendor sim vpn nginx gcal jobs stack).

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
