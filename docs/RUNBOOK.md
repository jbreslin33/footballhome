# Football Home runbook — the ONE procedure doc

Owner 2026-12-04: "we need clear order on these things and one source doc
that describes procedure."  Every other doc points here for *how to do it*:
change the site, add a migration, deploy, start a new server.  If a step
here is wrong, fix it here (same commit as the tooling change).

Contents: [How we work](#how-we-work) · [The order for any change](#the-order-for-any-change) ·
[Migrations](#migrations) · [Deploy](#deploy) · [Health checks](#health-checks) ·
[New server](#new-server-disaster-recovery) · [Never](#never)

---

## How we work

- **One checkout, and it is live:** `/srv/footballhome` on the home server
  serves footballhome.org.  Edits there go live as soon as they ship (see
  the order below); there is no staging copy.  (The per-developer dev stacks
  in `dev-environment.md` were never set up; not the path.)
- **Commit to `main` and push.**  `git-sync-push.timer` also pushes `main`
  every 10 min.  No PRs needed.
- **Several sessions work at once** (James, Luke, several Claude sessions).
  So: stage and commit **by path** (never `git add -A`); leave other
  people's uncommitted edits alone; deploys and migrations take a lock
  (`scripts/deploy-lock.sh`, `make deploy-status` shows who holds it).
- Wording, labels and policy facts live in DB rows (`message_templates` …),
  changed by migration, not in code.

## The order for any change

Do the steps that apply, in this order:

| # | Step | Command | When |
|---|---|---|---|
| 1 | Pick a migration number | `ls database/migrations \| sort -V \| tail -3` + `git status` | DB change (schema, data, wording) |
| 2 | Write the file | `database/migrations/NNNN-what-it-does.sql` | DB change |
| 3 | **Apply + record it** | `make migrate-one F=NNNN-what-it-does.sql` | DB change |
| 4 | Build + restart the backend | `make deploy`, then verify (below) | C++ under `backend/` changed |
| 5 | Bust the browser cache | bump `?v=` on the changed script in `frontend/index.html` | frontend JS/CSS changed |
| 6 | Hard-refresh and check it | browser | always |
| 7 | Commit by path + push | `git add <your files> && git commit && git push origin main` | always |

Why this order: the migration lands before the code that needs it (the
backend would otherwise query tables that do not exist yet); frontend files
are served straight from the checkout, so they are live the moment they are
saved, which is why `?v=` matters.

## Migrations

Forward-only SQL files in `database/migrations/`, applied in numeric order
by `database/migrations/run-migrations.sh`.  `schema_migrations` holds
one row per applied file (the **filename** is the key, so the number is only
for ordering).

### Commands

| Command | What it does |
|---|---|
| `make migrate-status` | Lists pending files and changes nothing. ⚠ STALE marks a file that is probably already applied (below). Exit 1 if any are stale. |
| `make migrate-one F=<file>` | Applies ONE file and records it. **This is how you apply your migration.** |
| `make migrate-record F=<file> NOTE="…"` | Records a file as applied **without running it**: it was applied by hand, or must never run. |
| `make migrate` | Applies every pending file. Run `make migrate-status` first. It refuses to run anything while a stale file exists. |

All of them run without `sudo` here (the runner calls `sudo podman`, which
is passwordless) and work from a Claude/tool shell (no hang).

### Rules

1. **Never apply a migration with `psql < file` by hand.**  That is a
   two-step job (run it, then INSERT the `schema_migrations` row) and the
   second step kept getting skipped: on 2026-12-04, 66 applied files had no
   row, so a plain `make migrate` would have run all 66 again on live data.
   `make migrate-one` does both steps.
2. **Number:** the next free number at the moment you write the file.
   Re-run the `ls` after writing (another session may have taken it the same
   minute).  On a clash, renumber **your** uncommitted file, never an applied
   one.  Old duplicate numbers (`1265-…` ×2 etc.) are harmless (filename is
   the key).
3. **Write it to be safe to run twice where you can:** `BEGIN; … COMMIT;`,
   `CREATE … IF NOT EXISTS`, `INSERT … WHERE NOT EXISTS` / `ON CONFLICT DO
   NOTHING`.
4. **One-off data fixes** (merging people, login emails, invoice fixes) are
   migrations too, never ad-hoc `psql` writes.  Third-party PII (contacts)
   goes into the DB directly, never into a committed migration file.
5. The live database plus its backups is the schema of record.
   `database/data/00-schema.sql` has not been kept in step since 2026-07
   and is only used by `make rebuild`, which you never run here.

### Stale migrations (the guard)

A pending file that git committed **more than an hour before the newest
recorded migration** is flagged STALE.  The normal flow is write, apply,
commit, so a committed file with no row almost always means it was applied
by hand and never recorded, or it was skipped on purpose.  `make migrate`
(and `./setup.sh`, which calls it) will not apply anything while one
exists.  To clear one:

1. Read the file and check the database: is its table/row/wording there?
2. Already there (or it must never run): `make migrate-record F=<file> NOTE="already applied by hand"`.
3. Genuinely new: `make migrate-one F=<file>`.

## Deploy

| Changed | Do |
|---|---|
| Frontend (`frontend/…`) | Nothing to deploy. Bump `?v=` in `index.html`, then hard-refresh. |
| Backend C++ (`backend/…`, `shared/…`) | `make deploy` (incremental, ~1 min, in the persistent `footballhome_builder` container) |
| Backend misbehaves inexplicably | `make deploy-clean` (full image build) |
| Backend Dockerfile / base image / packages | `make builder-up`, then `make deploy` |
| DB | `make migrate-one F=…` (above) |
| Game engine (`game/…`) | `make game-deploy` (its own pipeline; club-app sessions leave `game/` alone) |

**Verify every backend deploy.**  `podman-compose` can report success while
the old container keeps running:

```bash
sudo podman ps --format '{{.Names}} {{.CreatedAt}}' | grep backend     # created just now?
sudo podman exec footballhome_backend grep -c <new-symbol> /app/build/server   # ≥ 1
```

Screens stuck loading after a restart: `sudo podman exec footballhome_frontend nginx -s reload`
(the backend's new IP gives nginx a 502 until it reloads).

**Locks.**  `make deploy`, `deploy-clean`, `restart-backend`, `migrate`,
`migrate-one`, `migrate-record` all go through `scripts/deploy-lock.sh` and
refuse while someone else holds it.  Run a deploy/restart/migration command
by hand?  Wrap it: `scripts/deploy-lock.sh "what" <command…>`.

## Health checks

```bash
bash scripts/setup/check.sh     # does this box match git? timers, containers, secrets sealed, migrations, sudo, nginx
make migrate-status             # pending / stale migrations
make deploy-status              # who is deploying
```

A ✗ in `check.sh` names the step to re-run.  Anything the server needs that
is not a `setup.sh` step is a bug: put it in `scripts/setup/` in the same
change, never only by hand.

---

## New server (disaster recovery)

Owner 2026-11-19: "we need backups so we can start on new server if needed
if this one crashes".

### What lives where

| Piece | Off-site copy | Kept up to date by |
|---|---|---|
| Code, migrations, frontend | GitHub `jbreslin33/footballhome` | `git-sync-push.timer` (user timer, every 10 min): pushes `main` |
| Secrets (`env`, scrape VPN, APSL login, LeagueApps keys, Android signing key) | `env.age`, `scrape-vpn.conf.age`, `apsl-credentials.conf.age`, `fh-secrets.tar.age` (+ `fh-secrets.manifest`, names only) in that repo | by hand after changing one: `age -p -o env.age env`; `bash scripts/seal-secrets.sh` for the files. `check.sh` shows ✗ when something changed since its seal |
| Database (everything: people, payments, events, uploaded files, logos …) | GitHub `jbreslin33/footballhome-backups`: `daily/<date>/` last 3, `weekly/<date>/` last 4, plus `blobs/<table>/<key>/` for the write-once tables (coaching-book pages, official roster PDFs), each uploaded once | `backup-db.timer` (root, 3am) → `scripts/backup-db.sh` → `scripts/backup-offsite.sh`; red on the sync line (Members/Tuition/Payments/Finances) if it fails or stops |

**Not backed up anywhere — on this disk only** (a rebuild comes back without
them; open decision 2026-12-05 where they should go):

| On disk | What | Size |
|---|---|---|
| `frontend/exhibit/video/brian-breslin.mp4`, `brian-breslin-clips/`, `video/_work/` | the tribute montage the exhibit page plays, and its sources | 0.85 GB |
| `frontend/images/security/` | lock-up gate photos (`facility_lockup_photos.file_path` points here) | 17 MB |
| `frontend/images/posts/`, `frontend/images/exercises/` | ad/post images and coach exercise photos | 0.3 GB |
| `archive/newspapers-fullres/` | Newspapers.com page scans, incl. pages sent from the phone | 1.5 GB |
| `~/.claude/projects/-srv-footballhome/memory/` | the assistant's project memory | small |
| `~/football-data/` | open match data for the game benchmarks (re-downloadable, see its README) | 15 GB |
| `/srv/teacherhome`, nginx sites `teacherhome` + `soccerhome`, their rootless containers | other projects on this box; nothing in this repo sets them up | — |

Rebuilt from git or the database, so not a loss: club/league crest caches,
proposal PDFs, exhibit print exports, game clips, `backups/` (local dumps).

You need **two secrets that are not on any server**.  Keep both in your
password manager:

1. the **age passphrase** for `env.age` (and the other `.age` config files);
2. the **database backup key**: the whole file
   `~/.config/footballhome/backup-age-key.txt` on the old server (starts
   `# created:`, has a line `AGE-SECRET-KEY-1…`).  Without it the database
   backups cannot be opened.  Its public half is
   `scripts/backup-age-recipient.txt` (safe to share).

### Steps

`./setup.sh` does all of it: packages, time zone, sudo rules, secrets, podman,
nginx, the containers, the database restore, the migrations, every timer and
the scraper VPN.  It is safe to run again at any time on a live box: it never
restores over the club's data, and the migration step refuses stale files
(above).

```bash
# 1. The backup key from the password manager:
mkdir -p ~/.config/footballhome && chmod 700 ~/.config/footballhome
nano ~/.config/footballhome/backup-age-key.txt && chmod 600 ~/.config/footballhome/backup-age-key.txt

# 2. A GitHub credential (the backups repo is PRIVATE; the same credential later pushes code + backups).
#    User jbreslin33, password = a personal access token with repo access:
sudo apt-get install -y git
git config --global credential.helper store
git ls-remote https://github.com/jbreslin33/footballhome-backups.git

# 3. Code
sudo mkdir -p /srv/footballhome && sudo chown $USER /srv/footballhome
git clone https://github.com/jbreslin33/footballhome /srv/footballhome
cd /srv/footballhome

# 4. Everything else: asks for the age passphrase (and sudo) once.  On a new box it first checks
#    steps 1 + 2 and says what is missing.  Restores the newest complete off-site backup into a
#    new database, then migrations newer than the backup.  ~30–40 min.
./setup.sh                      # unattended: AGE_PASSPHRASE='…' ./setup.sh

# 5. Does this box match git?  Every line ✓ (a ✗ names the step to re-run)
bash scripts/setup/check.sh
```

How the stack step decides: a database with fewer than 500 recorded
migrations is the db image's own seed (it fills an empty volume from
`database/data/`: ~3,100 scraped persons, migrations 001–071), not the
club's data, so the backup is restored.  `scripts/restore-db.sh` loads the
dump into a new empty database (`footballhome_restoring`), stops on any
`pg_restore` error with the live one untouched, and swaps it in by renaming;
what it replaced stays as `footballhome_replaced_<stamp>` until you drop it.

**Never start a second copy of the server while the first is still live**
without `--skip gcal,jobs` (and expect the backend's own senders to run):
the timers and the backend post to Instagram, write the Google calendar,
send texts/emails/pushes and enter scores, from whatever the restored data
says is due.  To rehearse the database half safely, restore into a scratch
container (History, 2026-12-05).

The restored backup carries its own `schema_migrations`, so step 3 applies
only files newer than the backup.  If it reports stale files, resolve them
as in [Stale migrations](#stale-migrations-the-guard) and run `make migrate`.

Then:
- **DNS** (GoDaddy) → the new IP, and once it resolves get the certificates:
  `./setup.sh --only nginx` (LE_EMAIL comes from `env`).
- **GitHub pushes** (code timer + off-site backups) use the credential from step 2.
- **lbreslin**: an account in group `footballhome` (setup-base makes the group;
  `sudo usermod -aG footballhome lbreslin`). The sudo rules are per group.

Re-run any one step: `./setup.sh --only <step>` (base sudoers age podman node
chrome env scraper vendor sim nginx stack gcal jobs vpn).

### Check the backups are working

```bash
bash scripts/setup/check.sh                   # "Off-site database backup": ✓ with last night's date
journalctl -u backup-db -n 20 --no-pager      # last night: "Off-site backup <date> done"
systemctl --user list-timers | grep git-sync  # code push timer is on
journalctl --user -u git-sync-push -n 5       # "pushed N commit(s)" / DIVERGED
```

Restore test (2026-11-19): a backup was restored into a scratch database on
the old server and its row counts matched production.  Restore is one
script: `scripts/restore-db.sh` (`YES=1`; it says what to run next).

---

## Never

- `make rebuild` / `make safe-rebuild` / `make emergency-rebuild` on this
  server: they wipe the database and load the stale `00-schema.sql`.
- `psql < migration.sql` without recording it: use `make migrate-one`.
- `make migrate` without looking at `make migrate-status` first.
- Point a compose file at the production Postgres volume.
- Commit the decrypted `env`, dumps, or credentials.
- Change the server by hand without a `scripts/setup/` step.

## History

- 2026-12-05: rebuild audit + a restore rehearsal in a scratch container
  (`podman run --network none` of the db image, then `CONTAINER=<it>
  SKIP_FETCH=1 RESTORE_DIR=<copy> YES=1 bash scripts/restore-db.sh`).
  Found and fixed: the off-site push had failed every night since 12/02
  (every push was a parentless commit, so git re-sent the whole 2 GB repo
  each night until it passed GitHub's 2 GiB pack limit → HTTP 500; now each
  day is its own branch of child commits and no push carries more than
  150 MB); a new box never restored (the image's seed has
  3,128 persons, the test was "any persons?"); the restore over the seed
  schema could not replace `persons`/`teams` (now: new database, swap);
  `jit = off` (mig 1458) was lost by a restore (now `db-settings.sql` in each
  backup); the game image could not be built by setup (`--build-context`);
  timers went on before the database was back; the scraper came up outside
  the app network; time zone, `podman.socket`, `podman-restart` and ffmpeg
  were this box's installer state, not setup steps.

- 2026-12-04: one runbook (this file) replaces the procedure parts of
  `disaster-recovery.md`, `dev-environment.md`, README, AGENTS.md and
  CONVENTIONS.md.  66 migrations found applied-but-unrecorded; the runner
  got `--status / --only / --record`, the stale guard, a `note` column on
  `schema_migrations`, and lost the stdin hang.
- 2026-12-01: off-site copies had stopped on 11/24 (GitHub HTTP 500 on the
  push) and from 11/27 every run hit the unit's 600 s timeout (the
  coaching-books library made each dump ~2 GB).  Rewritten: blob tables go
  up once per key, the nightly dump leaves their data out, the unit allows
  an hour, and the job beats `backup_offsite` on the sync line (mig 5225).
- Until 2026-10: the plain `.sql` dump was committed to the backups repo.  It
  passed GitHub's 100 MB file limit in early October and every push failed
  silently; the last good off-site copy was 2026-09-30.  That repo was
  **public**; the encrypted rewrite (2026-11-19) replaced its history.
