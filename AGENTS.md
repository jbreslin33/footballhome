# Agent instructions (Football Home)

## How we develop (read this first)

**The one procedure doc: [`docs/RUNBOOK.md`](docs/RUNBOOK.md)** — the order
for any change, migrations, deploy, health checks, new server.

- Everyone works in the live checkout `/srv/footballhome` and commits to
  `main` (stage by path; other sessions' edits share the tree).
- **Migrations:** `make migrate-one F=<file>` (applies + records).  Never
  `psql < file` by hand, never `make migrate` without `make migrate-status`.
- Do **not** claim a change is live on footballhome.org until it shipped
  (migration applied, backend deployed if C++ changed, `?v=` bumped).
- Never point a dev compose file at the production Postgres volume.

## Cursor Cloud specific instructions

Use the environment in `.cursor/environment.json` (Docker stack + secrets),
not a bare JIT clone without DB.

### Boot expectations

- Docker daemon: `scripts/dev/cloud-start.sh`
- `db` / `backend` / `frontend`: `scripts/dev/cloud-stack.sh` (tmux `stack`)
- Decrypted `env` from Runtime Secret `AGE_PASSPHRASE`
- DB mirror from `backups/dev-mirror.sql.gz` or Runtime Secret `DEV_MIRROR_URL`

```bash
docker compose --env-file env ps
./scripts/dev/restore-mirror.sh          # if not already restored
curl -sI http://localhost:3000 | head -5
```

If `env` is missing:

```bash
AGE_PASSPHRASE="$AGE_PASSPHRASE" ./scripts/setup/setup-age.sh
./scripts/dev/cloud-stack.sh &
```

### Test UI (Members / Person / Club Admin)

1. Mirror restored
2. Membership → Sync now (LeagueApps → mirror DB → render)
3. Exercise the change on `:3000`
4. Hard-refresh if needed

### Backend / migrations (dev)

```bash
docker compose --env-file env up -d --build backend   # after C++ changes
make migrate
```

### Ship reminder (print anytime)

```bash
./scripts/dev/ship-to-live.sh      # the RUNBOOK order, one screen
```

Backend builds are incremental since 2026-10-21: `make deploy` compiles
only what changed in the persistent `footballhome_builder` container
(~1 min end to end). `make deploy-clean` = the full hermetic image
build — use it when the binary misbehaves inexplicably, and rerun
`make builder-up` after any backend/Dockerfile base-image or package
change. Builds hold /tmp/footballhome-build.lock, so parallel sessions
can't corrupt each other's compile. Deploys/restarts/migrations are
locked too (since 2026-11-29): `make deploy`, `deploy-clean`,
`restart-backend` and `migrate` go through `scripts/deploy-lock.sh`,
which writes "who running what since when" into `.deploy.lock` and
refuses (exit 1, prints the holder) if someone else is mid-deploy.
`make deploy-status` shows it. If you run deploy/restart/migration
commands BY HAND (e.g. sudo podman because sudo make needs a password),
wrap them: `scripts/deploy-lock.sh "hand restart" <command...>`.

### Do not

- Wipe the cloud DB without asking (`make rebuild` is destructive)
- Commit decrypted `env`, dumps, or credentials
- Assume Podman in Cloud (use Docker; Makefile detects it)
- Edit production as the default path

## General project rules

Follow `CONVENTIONS.md` (LeagueApps membership: LA → DB → render).
Design docs under `docs/`. Development chain: `docs/dev-environment.md`.
