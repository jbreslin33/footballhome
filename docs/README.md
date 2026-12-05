# Documentation Index

Root documentation is intentionally small. Use the document closest to the code
or decision you are working on.

## Canonical Documents

- `../CONVENTIONS.md`: project-wide engineering rules and source-of-truth
  boundaries.
- `../README.md`: product overview, quickstart, and common workflows.
- `RUNBOOK.md`: THE procedure doc — the order for any change, migrations,
  deploy, health checks, and starting the server on a new box.
- `../sim/README.md`: simulator entrypoint and context map.
- `../sim/DESIGN.md`: simulator active design and roadmap.

## Topic Designs

- `calendar-design.md`: Google Calendar and RSVP layering design.
- `operations-design.md`: active cross-cutting operational follow-ups.
- `dev-environment.md`: per-developer dev stacks — designed, not in use
  (see `RUNBOOK.md`).
- `SCRAPER_VPN.md`: scraper VPN setup and operations.

## Aider Context Maps

- `aider/README.md`: folder-level rules for AI/aider file-pack maps.
- `aider/calendar.md`: copy/paste file packs for Google Calendar/event work.
- `aider/communications.md`: copy/paste file packs for messages, socials, and
  poster/flyer communications work.
- `aider/members.md`: copy/paste file packs for the Members screen.
- `aider/membership.md`: copy/paste file packs for LeagueApps membership work.
- `aider/payments.md`: copy/paste file packs for payment work.
- `aider/rosters.md`: copy/paste file packs for roster work.
- `aider/rsvp.md`: copy/paste file packs for RSVP work with small local models.
- `aider/sim.md`: copy/paste file packs for simulator work.

## Architecture Decision Records

Use `adr/` for durable decisions that cross subsystem boundaries or should remain
stable after active design docs move on.