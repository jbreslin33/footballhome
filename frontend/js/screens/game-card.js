// GameCardScreen — #card/<match>/<team>/<post>: one game's Instagram card,
// drawn signed out from the pure lineup (LineupViewer / GameLineup).
//
// Owner 12/04: game posts go out on their own — ⚽ Game Announcement 72 h
// before kickoff (every team), ⚔️ Starters & Bench 24 h before (men) — and "no
// login. it should not rely on player or coach etc. but use what is there in
// the inheritance tree".  scripts/auto-game-posts.js opens this page in
// headless Chrome, waits for window.__fhCard.state === 'ready', takes the
// caption and the recorded beam clip (__fhCard.record()) and hands them to the
// server, which publishes (SocialController::checkScheduledMatchPosts).
//
// It is the same card a coach posts by hand (SocialPostCard, the non-live
// post version): same crests, sponsor, beam and caption.  Nothing on it is
// private — it is what Instagram shows.
class GameCardScreen extends Screen {
  constructor(navigation, auth) {
    super(navigation, auth);
    this.viewer = new LineupViewer();
  }

  render() {
    const el = document.createElement('div');
    el.className = 'screen';
    el.innerHTML = `<div style="max-width:560px; margin:24px auto; padding:0 12px;">
        <div data-card-host><div id="spc-image-area" class="spc-image" style="min-height:200px;"></div></div>
        <div data-card-status style="margin-top:10px; font-size:0.85rem; opacity:0.7;"></div>
      </div>`;
    this.element = el;
    return el;
  }

  _status(state, extra = {}) {
    window.__fhCard = { state, ...extra };
    const s = this.find('[data-card-status]');
    if (s) s.textContent = state === 'error' ? `⚠ ${extra.error}` : state;
  }

  async onEnter(params = {}) {
    const matchId = Number(params.matchId), teamId = Number(params.teamId), type = params.type;
    this._status('loading');
    try {
      // A signed-out auth: plain fetch, so no 401 ever turns into a logout.
      const publicAuth = { fetch: (url, opts) => fetch(url, { credentials: 'same-origin', ...(opts || {}) }), isLoggedIn: () => false };
      if (window.MessageCopy) await MessageCopy.load(publicAuth).catch(() => {});
      const details = await GameLineup.details(matchId);
      const card = new SocialPostCard(publicAuth);
      card.matchId = matchId;
      card.teamId = teamId;
      card.matchContext = details;
      card.postTypeName = type;
      if (type === 'starters_bench') {
        const lu = await GameLineup.rosterData(matchId, { details, navigation: this.navigation, auth: publicAuth });
        if (!lu) throw new Error('no lineup set for this game');
        card.rosterData = lu.rosterData;
      }
      card.container = this.find('[data-card-host]');
      await card.generateImage();
      if (!card.animCanvas && !card.baseImage) throw new Error(card.imageErrorMessage || 'the card did not draw');
      this.card = card;
      this._status('ready', {
        caption: card.buildCaption(),
        still: card.generatedImageUrl || null,
        // The beam clip, recorded off the animated canvas like 🚀 Post live does.
        record: () => card.recordAnimClip(),
      });
    } catch (err) {
      console.error('[game-card]', err);
      this._status('error', { error: err.message || String(err) });
    }
  }
}

window.GameCardScreen = GameCardScreen;

// CarouselCardScreen — #carousel/<post>/<match.team>,<match.team>…: a weekend's games as the ONE
// Instagram carousel, drawn signed out (mig 5366; owner 12/04 "always carousel if more than 1 game on
// weekend").  The slides are the 🎞 weekend slideshow's own (WeekendSlides._drawSlide / _capture /
// _recordAll / _caption — the same drawing, capture, letterbox and caption a coach posts from the game
// page), fed from the public endpoints instead of the signed-in feed.  scripts/auto-game-posts.js reads
// window.__fhCard: { state, caption, slides: [{ match_id, team_id, slideType, still, pad }], record() }.
class CarouselCardScreen extends GameCardScreen {
  render() {
    const el = document.createElement('div');
    el.className = 'screen';
    el.innerHTML = `<div style="max-width:560px; margin:24px auto; padding:0 12px;">
        <div data-card-slides style="display:grid; grid-template-columns:1fr 1fr; gap:8px;"></div>
        <div data-card-status style="margin-top:10px; font-size:0.85rem; opacity:0.7;"></div>
      </div>`;
    this.element = el;
    return el;
  }

  // A feed-shaped game (what WeekendSlides reads) from /api/matches/:m, seen from our team.
  static _feedGame(matchId, teamId, d) {
    const home = String(d.home_team_id) === String(teamId);
    return {
      match_id: matchId,
      teams: [{ id: teamId, name: home ? d.home_team_name : d.away_team_name }],
      opponent: home ? d.away_team_name : d.home_team_name,
      is_home: home,
      starts_at: String(d.event_date || '').replace(' ', 'T'),
      location: d.venue_location || '',
    };
  }

  async onEnter(params = {}) {
    const type = params.type;
    const pairs = String(params.games || '').split(',').map(x => x.split('.').map(Number))
      .filter(([m, t]) => m > 0 && t > 0).slice(0, WeekendSlides.MAX_SLIDES);
    this._status('loading');
    try {
      if (!pairs.length) throw new Error('no games');
      const publicAuth = { fetch: (url, opts) => fetch(url, { credentials: 'same-origin', ...(opts || {}) }), isLoggedIn: () => false };
      if (window.MessageCopy) await MessageCopy.load(publicAuth).catch(() => {});
      const ws = new WeekendSlides(publicAuth, { navigation: this.navigation, escapeHtml: (t) => this.escapeHtml(t) });
      ws.open = type;
      const games = [];
      for (const [m, t] of pairs) {
        const d = await GameLineup.details(m);
        ws._details.set(m, d);
        games.push({ ev: CarouselCardScreen._feedGame(m, t, d), team_id: t });
      }
      const host = this.find('[data-card-slides]');
      const slides = [];
      for (const g of games) {
        const s = await ws._drawSlide(type, g.ev);
        slides.push({ ...s, match_id: g.ev.match_id, team_id: g.team_id });
        if (host) { const img = new Image(); img.src = s.dataUrl; img.style.width = '100%'; host.appendChild(img); }
      }
      const toData = (blob) => new Promise((resolve) => {
        if (!blob) return resolve(null);
        const r = new FileReader();
        r.onloadend = () => resolve(r.result);
        r.onerror = () => resolve(null);
        r.readAsDataURL(blob);
      });
      this._status('ready', {
        caption: ws._caption(games.map(g => g.ev)),
        slides: slides.map(s => ({ match_id: s.match_id, team_id: s.team_id, slideType: s.slideType, still: s.dataUrl, pad: s.pad })),
        // One full beam sweep per slide, recorded side by side (null where a slide can't record).
        record: async () => Promise.all((await ws._recordAll(slides)).map(toData)),
      });
    } catch (err) {
      console.error('[carousel-card]', err);
      this._status('error', { error: err.message || String(err) });
    }
  }
}

window.CarouselCardScreen = CarouselCardScreen;
