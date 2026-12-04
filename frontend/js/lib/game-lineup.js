// GameLineup — the pure lineup of one game: what the world may see, from the
// public endpoints only, so it works with nobody signed in (owner 12/04 "no
// login. it should not rely on player or coach etc. but use what is there in
// the inheritance tree … the coach view and player view should inherit from a
// view that has lineup pure").  The data side of LineupViewer (lib/viewer.js).
//
//   GET /api/matches/:m              teams, crests, kickoff, venue (card.matchContext)
//   GET /api/eligibility/lineup/:m   zones, positions, shares, formation, names
//   GET /api/eligibility/positions   the position list (GK, slot numbers)
//
// Names come off the lineup rows themselves (call-ups included — they are in
// the lineup like anyone else), so no roster or invites read is needed.  The
// pitch is drawn by the one pitch builder there is, GameCenterScreen's
// _buildRosterData (the posted, non-live card), on an unmounted screen — the
// signed-in pages draw the same pitch from the same method.
//
// Users: the public game card (#card/<match>/<team>/<post>, screens/game-card.js
// — the auto posts, mig 5353) and the weekend slideshow (weekend-slides.js).
class GameLineup {
  // Plain fetch: a signed-out page must never meet auth.fetch's 401 → logout.
  static async _json(url) {
    const res = await fetch(url, { credentials: 'same-origin' });
    const body = await res.json().catch(() => null);
    if (!res.ok || !body || body.success === false) throw new Error(`${url}: ${(body && body.message) || res.status}`);
    return body.data !== undefined ? body.data : body;
  }

  // The match as the card reads it (card.matchContext).
  static details(matchId) {
    return GameLineup._json(`/api/matches/${encodeURIComponent(matchId)}`);
  }

  static async positions() {
    if (!GameLineup._positions) {
      const d = await GameLineup._json('/api/eligibility/positions').catch(() => []);
      GameLineup._positions = Array.isArray(d) ? d : [];
    }
    return GameLineup._positions;
  }

  // { teamId, rosterData } for the ⚔️ Starters & Bench card, or null when the
  // game has nothing to draw (no starters, or everyone plays).
  static async rosterData(matchId, { details = null, navigation = null, auth = null } = {}) {
    if (typeof GameCenterScreen === 'undefined') return null;
    const [d, positionList] = await Promise.all([
      GameLineup._json(`/api/eligibility/lineup/${encodeURIComponent(matchId)}`),
      GameLineup.positions(),
    ]);
    if (!d || d.everyonePlays === true) return null;
    const rows = Array.isArray(d.lineup) ? d.lineup : [];
    if (!rows.some(r => r.zone === 'starter')) return null;

    const gc = new GameCenterScreen(navigation, auth);
    gc.matchId = Number(matchId);
    gc.matchDetails = details;
    gc.teamId = d.teamId || null;
    gc.positionList = positionList;
    gc.fieldSize = FIELD_SIZES[d.fieldSize] ? Number(d.fieldSize) : DEFAULT_FIELD_SIZE;
    gc.everyonePlays = false;
    const saved = d.formationCode;
    gc.formation = saved && gc._fieldSpec().formations[saved] ? saved : gc._fieldSpec().defaultFormation;
    gc.splitSquad = !!d.splitSquad;
    gc.zones = new Map(); gc.positions = new Map(); gc.benchOrder = new Map(); gc.shares = new Map();
    const byId = new Map();
    for (const row of rows) {
      const pid = Number(row.playerId);
      if (row.zone && row.zone !== 'not_selected') gc.zones.set(pid, row.zone);
      if (row.zone === 'starter' && row.positionId != null) gc.positions.set(pid, Number(row.positionId));
      if (row.zone === 'bench' && row.slotNumber != null) gc.benchOrder.set(pid, Number(row.slotNumber));
      if (row.zone === 'bench' && row.sharesPositionId != null && row.shareOrder != null)
        gc.shares.set(pid, { pos: Number(row.sharesPositionId), order: Number(row.shareOrder) });
      if (!byId.has(pid)) {
        const first = (row.firstName || '').trim(), last = (row.lastName || '').trim();
        byId.set(pid, { id: pid, name: `${first} ${last}`.trim(), lastName: last, jerseyNumber: null });
      }
    }
    gc.roster = [...byId.values()];
    gc.players = [];

    const pick = (zone) => gc.roster.filter(p => gc.zones.get(p.id) === zone);
    const byZone = { starter: pick('starter'), bench: pick('bench'), alternate: pick('alternate') };
    byZone.bench.sort((a, b) => (gc.benchOrder.get(a.id) ?? Infinity) - (gc.benchOrder.get(b.id) ?? Infinity));
    return { teamId: gc.teamId, rosterData: gc._buildRosterData(byZone) };
  }
}

window.GameLineup = GameLineup;
