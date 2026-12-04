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
