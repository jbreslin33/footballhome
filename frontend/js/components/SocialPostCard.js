// SocialPostCard - Instagram-style social media post preview card
// Auto-generates caption from match context on load. Editable inline.
class SocialPostCard {
  constructor(auth) {
    this.auth = auth;
    this.post = null;
    this.container = null;
    this.matchId = null;
    this.teamId = null;
    this.scorersText = '';
    this.playersPlayedText = '';
    this.postTypeName = null;
    this.matchContext = null;
    this.postTypeId = null;
    this.saving = false;
    this.rosterData = null;
    this.generatedImageUrl = null;
    this.baseImage = null;       // base card without beam (Image object)
    this.animCanvas = null;      // live animated canvas
    this._stopLighthouseAnim = null; // stop fn from LighthouseBeam.animate()
    this.animStartTime = null;   // persisted start time so beam angle survives re-renders
    this.imageError = false;
    this.imageErrorMessage = null; // actual err.message shown on screen when generation fails
    this.cardWidth = 540;
    this.cardHeight = 540;
    // Optional photo or video the user supplies (2026-08-28, owner: "we
    // need all posts to allow easy upload of photo or video and you
    // provide the other text graphics etc" / "we need to be able to post
    // with or without a video or photo upload").
    //
    //   null                        → the generated graphic alone, exactly
    //                                 as every post worked before this.
    //   { kind:'image', dataUrl }   → the photo becomes the card's
    //                                 background layer, under a scrim,
    //                                 with all the usual crests/text on
    //                                 top. Capture is unchanged from
    //                                 there: html2canvas renders the
    //                                 whole composed card.
    //   { kind:'video', dataUrl,    → the poster frame stands in for the
    //     posterDataUrl }             video in the on-screen preview so
    //                                 the coach can judge composition,
    //                                 and the real compositing happens
    //                                 server-side — see postNow, which
    //                                 uploads the raw video plus a
    //                                 transparent overlay PNG for ffmpeg.
    this.userMedia = null;
    // Set the moment the coach attaches or removes media: from then on
    // the locally composed card outranks any image_url already stored
    // against this post. See render()'s showStored.
    this._localPreviewWins = false;
    // Set only when an overlay render fails during a preview build, so
    // the result can say the clip is missing its club layer rather than
    // leaving that looking like the intended output.
    this._overlayFailed = null;
    // 🤝 Collaborators, ticked by default (mig 1183); repaints only its own row.
    this.collab = window.CollaboratorPicks ? new CollaboratorPicks(auth, () => {
      const row = this.container && this.container.querySelector('.spc-collab');
      if (row) row.innerHTML = this.collab.html((t) => this.escapeHtml(t));
    }) : null;
  }

  resolveAssetUrl(url) {
    if (!url) return '';

    const trimmed = String(url).trim();
    if (!trimmed) return '';

    // Route known external logo hosts through our own proxy (2026-08-22:
    // apslsoccer.com — Lighthouse's own crest — and r2.thesportsdb.com —
    // e.g. Real Central NJ, via opponent_logo_cache) so html2canvas's
    // cross-origin <img> fetch always gets CORS headers instead of either
    // rendering as a blank box or hanging the whole image-generation step
    // waiting on a server that never sends Access-Control-Allow-Origin.
    // Keep this list in sync with SocialController::handleLogoProxy's
    // allowlist — covers every host actually in teams.logo_url /
    // opponent_logo_cache today (verified via DB query).
    if (/^https:\/\/(se-team-service-production\.s3\.amazonaws\.com|www\.apslsoccer\.com|r2\.thesportsdb\.com)\//i.test(trimmed)) {
      return `/api/social/logo-proxy?url=${trimmed}`;
    }

    if (/^(https?:|data:|blob:)/i.test(trimmed)) return trimmed;
    return trimmed.startsWith('/') ? trimmed : `/${trimmed.replace(/^\/+/, '')}`;
  }

  // Pre-fetch a proxied logo as an authenticated blob and hand back a
  // blob: URL (2026-08-22, owner: "still getting image generation
  // failed. still has all these white slots for no reason") — the real
  // bug behind BOTH complaints: /api/social/logo-proxy requires a Bearer
  // token (SocialController::requireAdminLevel), but a plain <img src>
  // can never send one, so every proxied crest (apslsoccer.com,
  // thesportsdb.com) has always 401'd inside html2canvas's clone and
  // silently fallen back to the placeholder icon — that's the blank/
  // wrong-looking "white slot" box. Fetching with this.auth.fetch()
  // (which does attach the header) sidesteps that entirely. Only
  // proxy-eligible hosts need this — everything else still resolves
  // synchronously via resolveAssetUrl.
  async resolveImageForCanvas(url) {
    if (!url) return '';
    const trimmed = String(url).trim();
    if (!trimmed) return '';
    if (/^https:\/\/(se-team-service-production\.s3\.amazonaws\.com|www\.apslsoccer\.com|r2\.thesportsdb\.com)\//i.test(trimmed)) {
      // Hard timeout (2026-08-22, owner: "image gen failed again") — this
      // fetch has no built-in timeout of its own, and it runs BEFORE
      // generateImage()'s existing html2canvas timeout even starts, so a
      // stalled outbound request to the external logo host (our own
      // server's fetch, not the browser's) would otherwise hang the whole
      // generation with no escape. Falling back to the placeholder icon
      // beats hanging forever.
      const withTimeout = (promise, ms) => Promise.race([
        promise,
        new Promise((_, reject) => setTimeout(() => reject(new Error('Logo proxy fetch timed out')), ms)),
      ]);
      try {
        const res = await withTimeout(
          // The signed-out twin (mig 5353): the public game card draws these too.
          fetch(`/api/public/logo-proxy?url=${encodeURIComponent(trimmed)}`),
          8000
        );
        if (!res.ok) return '';
        const blob = await withTimeout(res.blob(), 8000);
        // data: URI, not a blob: object URL (2026-08-23, owner: "failed
        // to execute create pattern on canvas etc") — that's the actual
        // browser exception this was throwing: html2canvas's internal
        // image-ready check doesn't reliably wait for blob: URLs to
        // finish loading/decoding the way it does for normal URLs and
        // data: URIs, so it could hand a still-zero-size <img> to
        // ctx.createPattern(), which throws exactly that error. A data:
        // URI is available synchronously once this promise resolves —
        // no separate async decode step for html2canvas to race with.
        return await new Promise((resolve, reject) => {
          const reader = new FileReader();
          reader.onloadend = () => resolve(reader.result);
          reader.onerror = () => reject(new Error('Failed to read logo blob'));
          reader.readAsDataURL(blob);
        });
      } catch (e) {
        console.error('Logo proxy fetch failed:', e);
        return '';
      }
    }
    // Any OTHER external (cross-origin) URL must never reach html2canvas
    // directly (2026-08-23, owner: "same" — the createPattern error was
    // still happening after fixing the known 3 proxy hosts) — the
    // allowlist above only covers hosts seen in the DB at the time it
    // was written; a newly-scraped opponent_logo_cache row can point
    // anywhere. An un-proxied cross-origin <img> taints/breaks inside
    // html2canvas's capture the exact same way the original apslsoccer.com
    // gap did, throwing that same createPattern exception. Fall back to
    // the placeholder icon instead of ever risking that — a missing crest
    // beats a broken whole-image generation.
    if (/^https?:\/\//i.test(trimmed) && !trimmed.startsWith(location.origin + '/')) {
      return '';
    }
    return this.resolveAssetUrl(trimmed);
  }

  // Sub-pixel gradient guard (2026-08-24, owner: "got this on post to
  // instagram ... InvalidStateError: Failed to execute 'createPattern'
  // ... width or height of 0") — the real mechanism, finally pinned by
  // reading html2canvas 1.4.1's renderBackgroundImage(): it paints a CSS
  // gradient by creating a scratch canvas sized to the element's
  // background area, and its only guard is `width > 0 && height > 0`.
  // But it assigns those FRACTIONAL CSS pixels straight to
  // canvas.width/height, which truncate — so any size between 0 and 1
  // sails past the guard and yields a 0x0 canvas, and createPattern()
  // throws exactly that InvalidStateError.
  //
  // How the card gets there: the post card is a fixed-height flex
  // column, so the moment its content overflows (a match with lots of
  // goalscorers, a long venue, an extra accolade line) every flex item
  // shrinks a little — and a 1px gradient divider only has to lose a
  // hundredth of a pixel to become 0.99 and blow up the whole capture.
  // That's why this error kept coming back on some matches and not
  // others. The dividers now carry flex-shrink:0 so they can't get
  // there; this pass is the backstop for any gradient added later.
  //
  // Nudging the element back up to a whole pixel is preferred over
  // dropping its background — the divider stays visible. Only if it
  // still measures sub-pixel does the background go, because an
  // invisible hairline beats a failed post.
  hardenGradientsForCapture(root) {
    if (!root) return;
    const patched = [];
    for (const el of [root, ...root.querySelectorAll('*')]) {
      const cs = window.getComputedStyle(el);
      if (!cs.backgroundImage || cs.backgroundImage === 'none') continue;
      if (cs.display === 'none') continue;
      // Set unconditionally, and as an INLINE style, because that is the
      // part that survives into html2canvas's clone. The measurements
      // below happen in the live document; the clone lays out in its own
      // iframe and can land on slightly different sizes, so a guard that
      // only reacted to what we can measure here would miss a divider
      // that goes sub-pixel over there. flex-shrink:0 removes the
      // mechanism itself in both documents.
      el.style.flexShrink = '0';
      const before = el.getBoundingClientRect();
      if (before.width >= 1 && before.height >= 1) continue;
      if (before.width === 0 && before.height === 0) continue; // not laid out at all
      if (before.height < 1) el.style.minHeight = '1px';
      if (before.width < 1) el.style.minWidth = '1px';
      const after = el.getBoundingClientRect();
      let dropped = false;
      if (after.width < 1 || after.height < 1) {
        el.style.backgroundImage = 'none';
        dropped = true;
      }
      patched.push(`<${el.tagName.toLowerCase()}> ${before.width.toFixed(2)}x${before.height.toFixed(2)}` +
        ` -> ${after.width.toFixed(2)}x${after.height.toFixed(2)}${dropped ? ' (background dropped)' : ''}`);
    }
    if (patched.length) {
      console.warn('[SocialPostCard] sub-pixel gradient element(s) html2canvas would have thrown on:', patched);
    }
  }

  // Length of the posted clip, and how long one beam sweep takes inside
  // it — see LighthouseBeam for why the clip must stay a whole multiple
  // of the rotation (today: 30s of clip, 2 x 15s sweeps).
  postClipSeconds() {
    return (window.LighthouseBeam && window.LighthouseBeam.POST_CLIP_SECONDS) || 30;
  }

  beamRotationSeconds() {
    return (window.LighthouseBeam && window.LighthouseBeam.BEAM_ROTATION_SECONDS) || 15;
  }

  // A team crest, or — for a team we hold no logo for, or one whose logo
  // fails to load — the league's crest rather than a generic soccer ball
  // (owner, 2026-09-19: "don't default teams with no logo to soccer ball
  // lol use league logo for them"). The ball is only what is left when
  // the match has no league crest either.
  buildLogoInnerHtml(url, fallback = '⚽') {
    // The CORS proxy is html2canvas's problem and needs a Bearer token a
    // plain <img> cannot send, so the live card (buildCardHtml live:true)
    // points straight at the logo's own host. Routing it through the
    // proxy is what showed a ball for Oaklyn on the page while the
    // captured image had the crest.
    const resolvedUrl = this._liveLogos ? String(url || '').trim() : this.resolveAssetUrl(url);
    const crest = window.LeagueCrest ? window.LeagueCrest.resolve(this.matchContext || {}) : null;
    const crestSrc = crest && crest.src ? this.escapeHtml(crest.src) : '';
    const ballHtml = `<span style=&quot;font-size:2em;&quot;>${fallback}</span>`;
    const crestStyle = 'max-width:100%;max-height:100%;object-fit:contain;background:#ffffff;border-radius:8px;padding:4px;box-sizing:border-box;';
    const toBall = `this.onerror=null;this.outerHTML='${ballHtml}'`;

    if (!resolvedUrl) {
      return crestSrc
        ? `<img src="${crestSrc}" alt="" style="${crestStyle}" onerror="${toBall}">`
        : `<span style="font-size:2em;">${fallback}</span>`;
    }
    const onError = crestSrc
      ? `if(!this.dataset.fellBack){this.dataset.fellBack=1;this.style.cssText='${crestStyle}';this.src='${crestSrc}';}else{${toBall}}`
      : toBall;
    return `<img src="${this.escapeHtml(resolvedUrl)}" alt="" style="max-width:100%;max-height:100%;object-fit:contain;" onerror="${onError}">`;
  }

  init(container, matchId, teamId, postTypeName, matchContext, rosterData) {
    this.container = container;
    this.matchId = matchId;
    this.teamId = teamId;
    this.postTypeName = postTypeName;
    this.matchContext = matchContext || {};
    this.rosterData = rosterData || null;
    this.load();
  }

  load() {
    this.container.innerHTML = '<div style="padding:16px;opacity:0.5;font-size:0.85em;">Loading...</div>';

    const statsPromise = this.postTypeName === 'post_game'
      ? this.auth.fetch(`/api/social/match/${this.matchId}/stats`).then(r => r.json()).catch(() => ({ success: false, data: [] }))
      : Promise.resolve({ success: false, data: [] });

    const allEventsPromise = this.postTypeName === 'post_game'
      ? this.auth.fetch(`/api/stats/matches/${this.matchId}/events`).then(r => r.json()).catch(() => ({ data: [] }))
      : Promise.resolve({ data: [] });

    // Wording for the posted-state tools (message_templates kind
    // social_post, mig 503); a failure only costs those labels.
    const copyPromise = window.MessageCopy ? MessageCopy.load(this.auth).catch(() => {}) : Promise.resolve();

    Promise.all([
      this.auth.fetch(`/api/social/match/${this.matchId}/team/${this.teamId}`).then(r => r.json()),
      this.auth.fetch('/api/social/post-types').then(r => r.json()),
      statsPromise,
      allEventsPromise,
      copyPromise
    ]).then(([postsData, typesData, statsData, eventsData]) => {
      if (postsData.success) {
        const posts = postsData.data || [];
        this.post = posts.find(p => p.post_type === this.postTypeName) || null;
      }
      if (typesData.success) {
        const pt = (typesData.data || []).find(t => t.name === this.postTypeName);
        if (pt) {
          this.postTypeId    = pt.id;
          this.postTypeLabel = pt.display_name || '';
        }
      }
      this.matchStats = (statsData && statsData.success) ? (statsData.data || []) : [];

      // Auto-populate playersPlayedText from lineup (starters + subs) for our team
      if (this.postTypeName === 'post_game' && !this.playersPlayedText) {
        const allEvents = (eventsData && eventsData.data) ? eventsData.data : [];
        const teamName = (this.matchContext.home_team_id && String(this.matchContext.home_team_id) === String(this.teamId))
          ? this.matchContext.home_team_name
          : this.matchContext.away_team_name;
        const normalize = s => (s || '').toLowerCase().trim();

        const ourStarters = allEvents
          .filter(e => e.event_type === 'starter' && normalize(e.team_name) === normalize(teamName))
          .map(e => e.player_name);
        const ourSubs = allEvents
          .filter(e => e.event_type === 'sub_listed' && normalize(e.team_name) === normalize(teamName))
          .map(e => e.player_name);

        const lines = [];
        if (ourStarters.length > 0) lines.push(...ourStarters);
        if (ourSubs.length > 0) {
          if (lines.length > 0) lines.push('--- Subs ---');
          lines.push(...ourSubs);
        }
        if (lines.length > 0) this.playersPlayedText = lines.join('\n');
      }

      // Auto-generate if no existing post
      if (!this.post || this.post.post_id === null) {
        this.autoGenerate();
      } else {
        this.render();
      }
    }).catch((err) => {
      this.container.innerHTML = `<div style="padding:16px;color:#f44336;">Error loading post: ${err.message}</div>`;
    });
  }

  autoGenerate() {
    const caption = this.buildCaption();
    if (!this.postTypeId || !caption) {
      this.render();
      return;
    }
    this.auth.fetch('/api/social/posts', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        match_id: this.matchId,
        team_id: this.teamId,
        post_type_id: this.postTypeId,
        caption: caption,
        status: 'draft'
      })
    }).then(r => r.json()).then(data => {
      if (data.success) {
        // Re-fetch to get the full post data
        this.auth.fetch(`/api/social/match/${this.matchId}/team/${this.teamId}`)
          .then(r => r.json())
          .then(postsData => {
            if (postsData.success) {
              this.post = (postsData.data || []).find(p => p.post_type === this.postTypeName) || null;
            }
            this.render();
          });
      } else {
        this.render();
      }
    }).catch(() => this.render());
  }

  // Parse freeform scorers text into box score format:
  // "23' John Smith" → ⚽ John Smith
  // Two lines with same name → ⚽⚽ John Smith
  // "67' Bob Jones yellow" → 🟨 Bob Jones
  parseScorersBoxScore(text) {
    if (!text || !text.trim()) return '';
    const lines = text.trim().split('\n').map(s => s.trim()).filter(Boolean);
    const goalMap = new Map(); // key: lowercase name → {name, count, isOG}
    const cardLines = [];

    for (const line of lines) {
      // Strip leading time prefix e.g. "23' " or "45+"
      const clean = line.replace(/^\d+[+']?\s*/, '').trim();
      if (/yellow|🟨/i.test(clean)) {
        const name = clean.replace(/\(?yellow\s*card?\)?|🟨/gi, '').replace(/[()]/g, '').trim();
        if (name) cardLines.push({ type: 'yellow', name });
      } else if (/\bred\b|🟥/i.test(clean)) {
        const name = clean.replace(/\(?red\s*card?\)?|🟥/gi, '').replace(/[()]/g, '').trim();
        if (name) cardLines.push({ type: 'red', name });
      } else {
        const isOG = /\bOG\b|\bown\s*goal\b/i.test(clean);
        const name = clean.replace(/\bOG\b|\bown\s*goal\b/gi, '').replace(/\(assist:[^)]*\)/gi, '').replace(/[()]/g, '').trim();
        if (!name) continue;
        const key = name.toLowerCase();
        if (goalMap.has(key)) {
          goalMap.get(key).count++;
        } else {
          goalMap.set(key, { name, count: 1, isOG });
        }
      }
    }

    const result = [];
    for (const [, { name, count, isOG }] of goalMap) {
      result.push(`${'⚽'.repeat(count)}${isOG ? ' (OG)' : ''} ${name}`);
    }
    for (const { type, name } of cardLines) {
      result.push(`${type === 'yellow' ? '🟨' : '🟥'} ${name}`);
    }
    return result.join('\n');
  }

  buildCaption() {
    const m = this.matchContext;
    let homeName = 'Home';
    let awayName = 'Away';

    if (m.home_team_name) { homeName = m.home_team_name; }
    else if (m.homeTeam) { homeName = m.homeTeam; }
    else if (m.title && m.title.includes(' vs ')) {
      const parts = m.title.split(' vs ');
      homeName = parts[0].trim();
      awayName = parts[1].trim();
    }
    if (m.away_team_name) awayName = m.away_team_name;
    else if (m.awayTeam) awayName = m.awayTeam;
    // For calendar-synced matches with no away_team linked, parse from title
    if (awayName === 'Away' && m.title && / vs /i.test(m.title)) {
      awayName = m.title.split(/ vs /i)[1]?.trim() || 'Away';
    }

    homeName = this.titleCase(homeName);
    awayName = this.titleCase(awayName);

    const rawDate = m.event_date || m.date || m.match_date;
    let dateStr = '';
    let timeStr = '';
    if (rawDate) {
      const d = this.parseMatchDisplayDate(rawDate);
      if (d) {
        dateStr = d.toLocaleDateString('en-US', { weekday: 'long', month: 'long', day: 'numeric', year: 'numeric' });
        timeStr = d.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
      }
    }
    const venue = this.buildVenueString(m) || this.titleCase(m.venue_name || 'TBD');
    // Prefer the authoritative League: gcal tag (migration 297) — see
    // generateImage()'s matching hasLeagueTag branch — over
    // competition_name, which is often just the source system's raw
    // name (e.g. "INTERNAL" for scraped/manual matches, not a real
    // league label). source_name is empty for calendar-synced (women's)
    // matches — no APSL/CASA default there.
    const league = (m.league_tag && m.league_tag.trim()) || m.competition_name || (m.source_name ? 'APSL' : '');
    const isCASA = /casa/i.test(league);
    // Only a league we recognise gets its hashtag — this used to fall
    // through to #APSL for anything that wasn't CASA, the women's Tri
    // County games included.
    const leagueTag = isCASA ? '#CASA' : /apsl/i.test(league) ? '#APSL' : '';
    const leagueLine = league ? `\n${league} ⚽` : '';

    switch (this.postTypeName) {
      case 'starters_bench':
        return `⚔️ ${this.startersBenchTitle()}\n\n${homeName} vs ${awayName}${leagueLine}\n📅 ${dateStr}\n⏰ ${timeStr}\n📍 ${venue}\n\n#Lighthouse1893${leagueTag ? ' ' + leagueTag : ''} #PhillySoccer #StartingXI`;
      case 'game_day': {
        const gameDayLabel = this.getGameDayLabel(rawDate);
        const gameDayEmoji = gameDayLabel === 'GAME DAY' ? '' : gameDayLabel === 'TOMORROW' ? 'See you there! 💪' : 'Mark your calendars! 📌';
        return `⚽ ${gameDayLabel}!\n\n${homeName} vs ${awayName}${leagueLine}\n📅 ${dateStr}\n⏰ ${timeStr}\n📍 ${venue}${gameDayEmoji ? '\n\n' + gameDayEmoji : ''}\n\n#Lighthouse1893${leagueTag ? ' ' + leagueTag : ''} #GameDay #PhillySoccer`;
      }
      case 'lineup':
        return `📋 MATCH DAY SQUAD\n\n${homeName} vs ${awayName}${leagueLine}\n📅 ${dateStr}\n⏰ ${timeStr}\n📍 ${venue}\n\n#Lighthouse1893${leagueTag ? ' ' + leagueTag : ''} #MatchDaySquad #PhillySoccer`;
      case 'post_game': {
        const hs = m.home_team_score ?? m.home_score ?? '?';
        const as = m.away_team_score ?? m.away_score ?? '?';
        // Determine result from Lighthouse's perspective (we may be home or away)
        const isHome = String(m.home_team_id) === String(this.teamId);
        const ourScore = isHome ? Number(hs) : Number(as);
        const theirScore = isHome ? Number(as) : Number(hs);
        const result = ourScore > theirScore ? '🟢 WIN' : ourScore < theirScore ? '🔴 LOSS' : '🟡 DRAW';
        let statsLines = '';
        const stats = this.matchStats || [];
        if (stats.length > 0) {
          // Group goals by player, show ⚽⚽ for multiples
          const goals = stats.filter(s => s.event_type === 'goal' || s.event_type === 'own_goal');
          const cards = stats.filter(s => s.event_type === 'yellow_card' || s.event_type === 'red_card');
          const eventLines = [];
          if (goals.length > 0) {
            const goalMap = new Map();
            goals.forEach(g => {
              const key = String(g.player_id || g.player_name);
              if (goalMap.has(key)) {
                goalMap.get(key).count++;
              } else {
                goalMap.set(key, { name: g.player_name, count: 1, isOG: g.event_type === 'own_goal', assist: g.assist_player_name });
              }
            });
            for (const [, { name, count, isOG, assist }] of goalMap) {
              const og = isOG ? ' (OG)' : '';
              const ast = assist ? ` (assist: ${assist})` : '';
              eventLines.push(`${'⚽'.repeat(count)}${og} ${name}${ast}`);
            }
          }
          if (cards.length > 0) {
            cards.forEach(c => {
              eventLines.push(`${c.event_type === 'yellow_card' ? '🟨' : '🟥'} ${c.player_name}`);
            });
          }
          if (eventLines.length > 0) statsLines = '\n\n' + eventLines.join('\n');
        } else if (this.scorersText && this.scorersText.trim()) {
          // Manual scorers — parse into box score format
          const boxScore = this.parseScorersBoxScore(this.scorersText);
          if (boxScore) statsLines = '\n\n' + boxScore;
        }
        return `${result}\n\n${homeName} ${hs} - ${as} ${awayName}${leagueLine}\n📅 ${dateStr}\n📍 ${venue}${statsLines}\n\n#Lighthouse1893${leagueTag ? ' ' + leagueTag : ''} #PhillySoccer`;
      }
      default:
        return '';
    }
  }

  _copy(tier, tokens = {}) { return window.MessageCopy ? MessageCopy.block('social_post', tier, tokens) : ''; }

  // A post that went out can't be edited on Instagram, only deleted
  // there.  Owner 2026-09-30: "have a button if it says posted that we can
  // put that we deleted from insta so that it allows new post".  Two taps
  // (the first arms it, and disarms itself after a few seconds); the
  // backend turns the row back into a bare draft and the card reloads, so
  // caption and graphic are rebuilt from today's data.
  async _reopenPost(btn) {
    if (!this.post || !this.post.post_id || btn.disabled) return;
    if (btn.dataset.armed !== '1') {
      btn.dataset.armed = '1';
      btn.textContent = this._copy('reopen_confirm');
      clearTimeout(this._reopenDisarm);
      this._reopenDisarm = setTimeout(() => {
        if (!btn.isConnected) return;
        btn.dataset.armed = '';
        btn.textContent = this._copy('reopen_button');
      }, 6000);
      return;
    }
    clearTimeout(this._reopenDisarm);
    btn.disabled = true;
    try {
      const res = await this.auth.fetch(`/api/social/posts/${this.post.post_id}/reopen`, { method: 'POST' });
      const data = await res.json().catch(() => ({}));
      if (!res.ok || !data.success) throw new Error(data.message || `HTTP ${res.status}`);
      this._localPreviewWins = false;
      this.load();
    } catch (err) {
      btn.disabled = false;
      btn.dataset.armed = '';
      btn.textContent = this._copy('reopen_failed', { reason: err.message });
    }
  }

  // The publish button names the post it sends, so a coach flipping
  // between post types in Game Center always reads what "live" means.
  postButtonLabel() {
    return `🚀 Post live — ${this.typeLabel()}`;
  }

  render() {
    const p = this.post;
    if (this.onPostState) this.onPostState(this.postTypeName, p);
    const hasContent = p && p.post_id !== null;
    const isPosted = p && p.status === 'posted';
    const isScheduled = p && p.status === 'scheduled';

    // Icon and accent are presentation and stay here; the wording is
    // social_post_types.display_name, fetched alongside the post in init().
    const icons = {
      starters_bench: '⚔️',
      game_day: '⚽',
      lineup: '📋',
      post_game: '🏆'
    };
    const accentColors = {
      starters_bench: '#3b82f6',
      game_day: '#f59e0b',
      lineup: '#8b5cf6',
      post_game: '#22c55e'
    };
    const label = `${icons[this.postTypeName] || '📱'} ${this.typeLabel()}`;
    const accent = accentColors[this.postTypeName] || '#6b7280';

    // Caption for textarea
    const rawCaption = (hasContent && p.caption) ? p.caption : this.buildCaption();
    const caption = this.normalizeLegacyCaptionText(this.normalizeLegacyCaptionVenue(this.normalizeLegacyCaptionTime(rawCaption)));

    // Status badge
    let badge = '';
    if (isPosted) {
      badge = '<span class="spc-badge spc-badge-posted">✅ Posted</span>';
    } else if (isScheduled) {
      badge = `<span class="spc-badge spc-badge-scheduled">📅 Scheduled ${this.formatDate(p.scheduled_at)}</span>`;
    } else if (hasContent) {
      badge = '<span class="spc-badge spc-badge-draft">Draft</span>';
    }

    // Image area
    // Once the coach has attached or removed media in this session, the
    // card we're composing locally is the truth — the stored image_url is
    // a previous version of this same post and showing it would look like
    // the attach did nothing. Before they touch it, the stored image
    // still wins, so an already-published post keeps showing what
    // actually went out.
    //
    // Only a post that has gone out, or is queued to, shows its stored
    // image. A draft's image_url is whatever the card looked like the last
    // time someone saved it — after a redesign that is the OLD graphic
    // (owner, 2026-09-19: "why still a diff? like a table instead of what
    // insta would look like"), sitting under a live card that shows the
    // new one. A draft always draws the current card instead, so the
    // preview here and the card at the top of Game Center are one picture.
    const showStored = hasContent && p.image_url && (isPosted || isScheduled) && !this._localPreviewWins;
    let imageHtml = '';
    if (showStored) {
      imageHtml = `<div class="spc-image"><img src="${this.escapeHtml(p.image_url)}" alt="Post image"></div>`;
    } else if (this.baseImage) {
      // Animated canvas will be inserted here.
      // With a video attached, that canvas is showing the clip's POSTER
      // FRAME — the card composed against one still, because html2canvas
      // cannot render playing video (the real burn-in happens in ffmpeg
      // server-side). Unlabelled, that is indistinguishable from a photo
      // post, which is exactly how it was read: "video uploaded but it
      // looks like pic not video" (owner, 2026-08-28). Say so on the
      // image itself, where the confusion actually happens.
      imageHtml = `<div class="spc-image" id="spc-image-area" style="position:relative;">${this.userMedia && this.userMedia.kind === 'video' ? `
        <div style="position:absolute; left:8px; top:8px; z-index:3; display:flex; align-items:center; gap:6px;
                    background:rgba(0,0,0,0.72); color:#fff; border-radius:999px; padding:4px 10px;
                    font-size:0.7rem; font-weight:700; pointer-events:none;">
          🎬 VIDEO · still frame
        </div>` : ''}</div>`;
    } else if (this.imageError) {
      imageHtml = `
        <div class="spc-image spc-image-placeholder" id="spc-image-area">
          <div class="spc-image-placeholder-inner">
            <span style="font-size:1.5em;">⚠️</span>
            <span>Image generation failed — tap Regenerate below</span>
            ${this.imageErrorMessage ? `<span style="font-size:0.75em; opacity:0.8; font-family:monospace;">${this.escapeHtml(this.imageErrorMessage)}</span>` : ''}
          </div>
        </div>`;
    } else {
      imageHtml = `
        <div class="spc-image spc-image-placeholder" id="spc-image-area">
          <div class="spc-image-placeholder-inner">
            <span style="font-size:1.5em;">⏳</span>
            <span>Generating image...</span>
          </div>
        </div>`;
    }

    this.container.innerHTML = `
      <div class="spc-card" style="--spc-accent:${accent};">
        <div class="spc-header">
          <div class="spc-header-left">
            <div class="spc-avatar">📸</div>
            <div>
              <div class="spc-account">lighthouse1893sc</div>
              <div class="spc-post-type">${this.escapeHtml(label)}</div>
            </div>
          </div>
          ${badge}
        </div>
        ${imageHtml}
        <div class="spc-body">
          ${!isPosted ? `
          <div class="spc-media-row" style="display:flex; align-items:center; gap:8px; flex-wrap:wrap; margin-bottom:8px;">
            <label class="spc-btn spc-media-pick" style="margin:0;">
              ${this.userMedia ? '🔁 Replace photo/video' : '🖼️ Add photo or video'}
              <input type="file" class="spc-media-input" accept="image/*,video/*" style="display:none;">
            </label>
            ${this.userMedia ? `
              <span class="spc-media-name">
                ${this.userMedia.kind === 'video' ? '🎬' : '🖼️'} ${this.escapeHtml(this.userMedia.fileName || 'selected')}
              </span>
              <button type="button" class="spc-btn spc-btn-clear-media">✕ Remove</button>
              ${this.userMedia.kind === 'video' ? `
                <div class="spc-media-hint" style="flex-basis:100%;">
                  The card above shows one still from your clip. The video itself is composited
                  server-side — hit <strong>🎬 Build preview</strong> below to watch the real thing.
                </div>` : ''}
            ` : `
              <span class="spc-media-hint">Optional — without one you get the club graphic.</span>
            `}
          </div>` : ''}
          ${this.postTypeName === 'post_game' && !isPosted ? `
          <div class="spc-scorers-row">
            <label class="spc-scorers-label">⚽ Scorers &amp; cards (one per line → caption)</label>
            <textarea class="spc-scorers" rows="3" placeholder="e.g. 23' John Smith&#10;67' John Smith&#10;45' Bob Jones yellow">${this.escapeHtml(this.scorersText || '')}</textarea>
          </div>
          <div class="spc-scorers-row">
            <label class="spc-scorers-label">👥 Lineup — a "---" line splits starters from bench (→ graphic)</label>
            <textarea class="spc-players-played" rows="6" placeholder="e.g. John Smith&#10;Jane Doe&#10;--- Subs ---&#10;Bob Jones">${this.escapeHtml(this.playersPlayedText || '')}</textarea>
          </div>` : ''}
          <textarea class="spc-caption" rows="6" ${isPosted ? 'disabled' : ''}>${this.escapeHtml(caption)}</textarea>
          <div class="spc-char-count"><span class="spc-char-num">${caption.length}</span> / 2,200</div>
        </div>
        <div class="spc-actions">
          ${!isPosted ? `
            <button class="spc-btn spc-btn-regen">🔄 Regenerate</button>
            <button class="spc-btn spc-btn-download-video">📹 Download Video</button>
            ${this.userMedia ? `<button class="spc-btn spc-btn-preview-media">🎬 Build preview</button>` : ''}
            <button class="spc-btn spc-btn-save" ${this.saving ? 'disabled' : ''}>💾 Save</button>
            <div class="spc-schedule-row">
              <input type="datetime-local" class="spc-schedule-input" value="${isScheduled && p.scheduled_at ? this.toLocalISOString(p.scheduled_at) : ''}" />
              <button class="spc-btn spc-btn-schedule">📅 Schedule</button>
            </div>
            <div class="spc-collab" style="width:100%;">${this.collab ? this.collab.html((t) => this.escapeHtml(t)) : ''}</div>
            <button class="spc-btn spc-btn-post">${this.escapeHtml(this.postButtonLabel())}</button>
          ` : `
            <div class="spc-reopen" style="display:flex; flex-direction:column; gap:6px; width:100%;">
              <span class="spc-media-hint">${this.escapeHtml(this._copy('reopen_hint'))}</span>
              <button type="button" class="spc-btn spc-btn-reopen">${this.escapeHtml(this._copy('reopen_button'))}</button>
            </div>
          `}
        </div>
      </div>
    `;

    this.attachListeners();

    // Re-attach the animated canvas to the fresh #spc-image-area div this
    // render() call just created (2026-08-22, owner: "image gen failed
    // again" — reproduced live: after Schedule/Save, the preview that had
    // been rendering fine goes completely blank). render() always rebuilds
    // the DOM from a string, which discards whatever <canvas> a prior
    // startAnimatedPreview() call inserted — this.animCanvas/this.baseImage
    // (the JS objects) survive fine, but nothing ever re-mounts the canvas
    // element unless this runs again. The old `!hasContent` guard was
    // backwards: hasContent just means a draft post ROW exists in the DB
    // (true almost immediately after load, well before any image is
    // actually uploaded), so it skipped the remount in nearly every real
    // case. Condition now mirrors the imageHtml branch above exactly:
    // remount whenever we're showing the generated-but-not-yet-uploaded
    // image (this.baseImage set, and NOT already displaying a real
    // uploaded p.image_url).
    if (this.baseImage && !showStored) {
      this.startAnimatedPreview();
    }

    // Auto-generate image if none exists
    if (!showStored && !this.baseImage) {
      this.generateImage();
    }
  }

  // Retries once before ever showing the user a stuck error state
  // (2026-08-23, owner: repeated "image gen failed" on both matches
  // that I could never once reproduce myself despite exhaustive
  // testing — genuinely intermittent, so a silent retry is the
  // pragmatic mitigation while the real root cause stays unconfirmed).
  // _generateImageOnce() does the actual work and re-throws on failure
  // instead of setting error state itself, so this wrapper decides
  // whether to retry or finally give up.
  async generateImage() {
    const maxAttempts = 2;
    for (let attempt = 1; attempt <= maxAttempts; attempt++) {
      try {
        await this._generateImageOnce();
        return;
      } catch (err) {
        console.error(`Image generation failed (attempt ${attempt}/${maxAttempts}):`, err);
        if (attempt >= maxAttempts) {
          this.imageError = true;
          this.imageErrorMessage = (err && err.message) ? String(err.message) : 'Unknown error';
          this.render();
          return;
        }
        await new Promise(resolve => setTimeout(resolve, 800));
      }
    }
  }

  // `overlayOnly` builds the SAME card with no background of its own —
  // no gradient, no photo — so html2canvas returns a transparent PNG of
  // just the scrim and the text/crests. That's the layer ffmpeg burns
  // onto an uploaded video server-side (see _buildOverlayPng / postNow).
  // THE card. One builder for both places it is seen: html2canvas
  // captures it for Instagram (_generateImageOnce), and Game Center shows
  // the very same markup live at the top of the page (`live`) — owner,
  // 2026-09-19: "the graphic we see at top should be same one we see for
  // insta... lets be consistent". Anything drawn here is drawn in both.
  //
  // `live` only changes how crests load: a plain <img> needs no CORS
  // proxy (that is html2canvas's problem), so the page skips the
  // authenticated blob round trip and a player with no admin token still
  // gets logos.
  async buildCardHtml({ overlayOnly = false, live = false } = {}) {
    this._liveLogos = live;
    const m = this.matchContext;
    const homeName = this.titleCase(m.home_team_name || m.homeTeam || 'Home');
    let awayName = this.titleCase(m.away_team_name || m.awayTeam || '');
    // For calendar-synced matches with no away_team linked, parse from title
    if (!awayName && m.title && / vs /i.test(m.title)) {
      awayName = this.titleCase(m.title.split(/ vs /i)[1]?.trim() || '');
    }
    awayName = awayName || 'Away';
    // Parallel, not sequential — each proxied logo fetch can take up to
    // its own 8s timeout on a slow connection (owner, 2026-08-23: "it
    // fails to show image on the post to insta from main"), and
    // awaiting them one after another nearly doubles the worst-case wait
    // before generateImage() either succeeds or times out — exactly the
    // kind of real-world mobile-network delay that's hard to reproduce
    // on a fast connection but very plausible on-site at a game.
    const resolveLogo = (url) => live ? Promise.resolve(String(url || '').trim()) : this.resolveImageForCanvas(url);
    const [homeLogo, awayLogo] = await Promise.all([
      resolveLogo(m.home_team_logo || ''),
      // away_team_logo already carries the fallback chain (opponent
      // aliases, name match, logo cache, then the league's own crest for
      // an opponent with no teams row) — EventController resolves all of
      // it. This used to substitute a hardcoded tcwsl.png here, which
      // branded every untagged informal match a women's league game.
      resolveLogo(m.away_team_logo || ''),
    ]);
    const rawDate = m.event_date || m.date || m.match_date;
    let dateStr = '', timeStr = '';
    if (rawDate) {
      const d = this.parseMatchDisplayDate(rawDate);
      if (d) {
        dateStr = d.toLocaleDateString('en-US', { weekday: 'short', month: 'short', day: 'numeric' });
        timeStr = d.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
      }
    }
    const venueStr = this.buildVenueString(m);
    // The forecast at the game's field (owner 12/04 "put weather on the
    // graphic for games"): EventWeather's line under when / where, on the
    // live card and the post alike; none on the result card.  Never holds
    // the card up — 4 s at most, then it draws without.
    let wxHtml = '';
    if (window.EventWeather && m.fh_event_id && this.postTypeName !== 'post_game') {
      const copy = window.MessageCopy && this.auth ? Promise.resolve(MessageCopy.load(this.auth)).catch(() => {}) : null;
      await Promise.race([Promise.all([EventWeather.load(), copy]), new Promise(r => setTimeout(r, 4000))]).catch(() => {});
      wxHtml = EventWeather.cardHtml(m.fh_event_id, this.postTypeName === 'game_day' ? 17 : 14);
    }
    // League detection (2026-08-22, owner: "apsl should be apsl delaware
    // river... unless we need a league: var in desc for gcal which i
    // think we do lol. that would inform a lot of things!") — m.league_tag
    // is the authoritative `League:` gcal tag (migration 297), set once by
    // ops on the calendar event and read verbatim here instead of guessed.
    // Falls back to the old team-name/competition scan only for matches
    // nobody has tagged yet.
    const hasLeagueTag = !!(m.league_tag && m.league_tag.trim());
    const competitionText = `${m.competition_name || ''} ${m.division_name || ''} ${m.home_team_name || ''} ${m.away_team_name || ''}`;
    const isCasa = hasLeagueTag
      ? /casa|liga\s*[12]/i.test(m.league_tag)
      : ((m.source_name === 'casa') || /casa|liga\s*[12]/i.test(competitionText));
    const isCustomMatch = !m.source_name; // calendar-synced or manually created (no source system)

    // Fetch accolades for both teams — optional, so a hard timeout here
    // too (owner, 2026-08-23: "it fails to show image on the post to
    // insta from main") rather than letting a slow/stalled request block
    // the whole generation before it even reaches the logo/html2canvas
    // steps that already have their own timeouts.
    const withTimeoutMs = (promise, ms) => Promise.race([
      promise,
      new Promise((_, reject) => setTimeout(() => reject(new Error('Accolades fetch timed out')), ms)),
    ]);
    const homeTeamId = m.home_team_id || null;
    const awayTeamId = m.away_team_id || null;
    let homeAccolades = [], awayAccolades = [];
    try {
      // Memoised per team: the live card rebuilds on every lineup tap.
      this._accolades = this._accolades || new Map();
      const accoladesFor = (id) => {
        if (!id) return Promise.resolve({ data: [] });
        if (!this._accolades.has(id)) {
          this._accolades.set(id, this.auth.fetch(`/api/teams/${id}/accolades`).then(r => r.json())
            .catch(err => { this._accolades.delete(id); throw err; }));
        }
        return this._accolades.get(id);
      };
      const fetches = [accoladesFor(homeTeamId), accoladesFor(awayTeamId)];
      const [homeRes, awayRes] = await withTimeoutMs(Promise.all(fetches), 8000);
      homeAccolades = (homeRes.data || []).filter(a => a.type === 'achievement');
      awayAccolades = (awayRes.data || []).filter(a => a.type === 'achievement');
      // Grab our tagline
      this.teamTagline = (homeRes.data || []).concat(awayRes.data || [])
        .filter(a => a.type === 'tagline' && [homeTeamId, awayTeamId].includes(this.teamId))
        .map(a => a.accolade)[0] || '';
      // If our team is home, use homeRes tagline; if away, use awayRes tagline
      const ourRes = (String(this.teamId) === String(homeTeamId)) ? homeRes : awayRes;
      const ourTaglines = (ourRes.data || []).filter(a => a.type === 'tagline');
      if (ourTaglines.length) this.teamTagline = ourTaglines[0].accolade;
    } catch (e) { /* accolades are optional */ }
    // Determine league display name — trust ops' own wording when tagged.
    let league;
    if (hasLeagueTag) {
      league = m.league_tag.trim();
    } else if (isCasa) {
      const div = `${m.division_name || ''} ${m.competition_name || ''} ${m.home_team_name || ''} ${m.away_team_name || ''}`;
      // Team 121 was deleted with the club's other retired teams
      // (migration 302), so no match can carry that id any more —
      // the division/competition text is the only signal left.
      const isLiga2 = /liga\s*2/i.test(div);
      if (isLiga2) league = 'Philadelphia CASA Select Liga 2';
      else league = 'Philadelphia CASA Select Liga 1';
    } else if (isCustomMatch) {
      league = ''; // Calendar-synced match — no league association
    } else {
      league = 'Delaware River Conference';
    }

    // Crest is a straight DB read off the match (migration 298); the
    // display name above is derived separately, and the two are
    // deliberately independent — an untagged match can still carry its
    // source system's crest.
    const crest = window.LeagueCrest ? window.LeagueCrest.resolve(m) : null;
    const leagueLogoSrc = (crest && crest.src) || null;

    // Build post-type-specific content
    let headerText = '', middleHtml = '', rosterHtml = '', leagueBadgeHtml = '';
    switch (this.postTypeName) {
      case 'game_day':
        headerText = this.getGameDayLabel(rawDate);
        middleHtml = this.buildImageMatchup(homeName, awayName, dateStr, timeStr, venueStr, homeLogo, awayLogo, homeAccolades, awayAccolades, true);
        leagueBadgeHtml = this.buildLeagueBadge(league, leagueLogoSrc, false);
        break;
      case 'lineup':
        headerText = 'MATCH DAY SQUAD';
        middleHtml = this.buildImageMatchup(homeName, awayName, dateStr, timeStr, venueStr, homeLogo, awayLogo, homeAccolades, awayAccolades);
        leagueBadgeHtml = this.buildLeagueBadge(league, leagueLogoSrc, true);
        rosterHtml = this.buildImageRoster();
        break;
      case 'starters_bench':
        headerText = this.startersBenchTitle();
        // With a pitch to draw, the matchup shrinks to one row so the
        // height goes to names a phone can actually read.
        middleHtml = this.hasPitch()
          ? this.buildImageMatchupCompact(homeName, awayName, dateStr, timeStr, venueStr, homeLogo, awayLogo)
          : this.buildImageMatchup(homeName, awayName, dateStr, timeStr, venueStr, homeLogo, awayLogo, homeAccolades, awayAccolades);
        leagueBadgeHtml = this.buildLeagueBadge(league, leagueLogoSrc, true);
        rosterHtml = this.buildImageStartersBench(leagueLogoSrc);
        break;
      case 'post_game':
        headerText = 'FULL TIME';
        middleHtml = this.buildImageScore(homeName, awayName, m, homeLogo, awayLogo);
        leagueBadgeHtml = this.buildLeagueBadge(league, leagueLogoSrc, false);
        break;
      default:
        headerText = 'MATCH DAY';
        middleHtml = this.buildImageMatchup(homeName, awayName, dateStr, timeStr, venueStr, homeLogo, awayLogo);
    }

    // Build goal scorers block for post_game graphic
    let goalScorerHtml = '';
    if (this.postTypeName === 'post_game') {
      const stats = this.matchStats || [];
      const ourGoals = stats.filter(s =>
        (s.event_type === 'goal' || s.event_type === 'own_goal') &&
        String(s.team_id) === String(this.teamId)
      );
      if (ourGoals.length > 0) {
        const goalMap = new Map();
        ourGoals.forEach(g => {
          const key = String(g.player_id);
          if (goalMap.has(key)) {
            goalMap.get(key).count++;
            goalMap.get(key).minutes.push(g.minute);
          } else {
            goalMap.set(key, { name: g.player_name, count: 1, minutes: [g.minute], isOG: g.event_type === 'own_goal' });
          }
        });
        const lines = Array.from(goalMap.values()).map(({ name, count, minutes, isOG }) => {
          const og = isOG ? ' <span style="opacity:0.6;font-size:0.85em;">(OG)</span>' : '';
          const mins = minutes.map(min => `${min}'`).join(', ');
          return `<div style="font-size:12px;color:rgba(255,255,255,0.95);line-height:1.7;">${'⚽'.repeat(count)} ${this.escapeHtml(name)}${og} <span style="opacity:0.6;font-size:0.9em;">${mins}</span></div>`;
        });
        goalScorerHtml = `
          <div style="width:100%;text-align:left;margin-bottom:10px;">
            <div style="font-size:10px;text-transform:uppercase;letter-spacing:2px;color:#f5d442;font-weight:700;margin-bottom:4px;">Goalscorers</div>
            ${lines.join('')}
          </div>
        `;
      }
    }

    // Lineup block for the post_game graphic — starters and bench split.
    const lineupBlock = this.postTypeName === 'post_game'
      ? this.buildImagePostGameLineup()
      : { html: '', rows: 0 };
    const playersPlayedHtml = lineupBlock.html;

    // Adjust size: taller for lineup with roster, or post_game with players/scorers.
    // The lineup case grows with the squad instead of sitting at a fixed
    // 640: a starting XI is taller than the halved flat list that height
    // was chosen for, and the graphic clips silently rather than
    // scrolling, so an unusually long bench would lose its last names
    // with nothing on the card to say so. Never shrinks below 640.
    const hasRoster = rosterHtml.length > 0;
    // The club section's own founding year (womens 1895, boys 1897, ...)
    // from club_sections via the match; 1893 is the club's.
    const foundedYear = Number(m.section_founded_year) || 1893;
    const pitchCard = this.postTypeName === 'starters_bench' && this.hasPitch();
    const announce = this.postTypeName === 'game_day';
    const hasPlayersPlayed = playersPlayedHtml.length > 0;
    const hasGoalScorers = goalScorerHtml.length > 0;
    const cardHeight = hasRoster ? 700
      : hasPlayersPlayed ? Math.max(640, 500 + lineupBlock.rows * 23)
      : hasGoalScorers ? 580 : announce ? 640 : 540;
    // Instagram crops a feed post taller than 4:5 (1080×1350) from both
    // ends — exactly where the header and the sponsor footer sit. The
    // tall cards (roster at 700, a long post_game lineup) can't shrink
    // without clipping names, so the card WIDENS to sit exactly at 4:5
    // instead; squarer cards keep the 540 floor. The backend already
    // fits video to the overlay's own ffprobed size, so the wider card
    // flows through every path unchanged.
    const cardWidth = Math.max(540, Math.ceil(cardHeight * 0.8));
    // Game Center's live card (live + rosterData.live) is never posted, so
    // it grows to fit everything — the A:/P:/Dues notes under each name —
    // instead of clipping at the post's height (owner 2026-11-12: "since
    // its not insta we can make it longer").  The post keeps its size.
    const grow = live && !overlayOnly && !!(this.rosterData && this.rosterData.live);

    // Background layer. Three cases, in priority order:
    //   overlayOnly → nothing (transparent, for the ffmpeg video burn)
    //   user media  → their photo, or a video's poster frame, cover-fit
    //   neither     → the club gradient, i.e. every post before this
    // The layers are absolutely positioned against the card, whose
    // containing block is its padding box — so they fill the card right
    // up to the inside of the gold border, which is what we want.
    const backdropSrc = this.userMedia
      ? (this.userMedia.kind === 'video' ? this.userMedia.posterDataUrl : this.userMedia.dataUrl)
      : null;
    const cardBackground = (overlayOnly || backdropSrc)
      ? 'background:transparent;'
      : 'background:linear-gradient(160deg, #0033a0 0%, #003fbf 30%, #0044cc 55%, #002080 100%);';
    const backdropHtml = (!overlayOnly && backdropSrc)
      ? `<img src="${backdropSrc}" style="position:absolute;inset:0;width:100%;height:100%;object-fit:cover;z-index:0;" />`
      : '';
    // A scrim only exists to keep white text readable over photography,
    // so it appears exactly when there IS something underneath: real
    // media now, or the video this overlay is destined for. Darkest at
    // top and bottom, where the header and the sponsor footer sit.
    const scrimHtml = (overlayOnly || backdropSrc)
      ? `<div style="position:absolute;inset:0;z-index:1;background:linear-gradient(180deg, rgba(0,20,60,0.82) 0%, rgba(0,20,60,0.38) 38%, rgba(0,20,60,0.55) 62%, rgba(0,20,60,0.88) 100%);"></div>`
      : '';

    const html = `
      <div style="
        width:${cardWidth}px; ${grow ? `min-height:${cardHeight}px;` : `height:${cardHeight}px;`}
        ${cardBackground}
        color:#fff; text-align:center; position:relative; overflow:hidden;
        font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif;
        display:flex; flex-direction:column; justify-content:flex-start; align-items:center;
        padding:${hasRoster ? '20px 28px 16px' : '20px 30px 16px'};
        box-sizing:border-box;
        border:4px solid #f5d442;
      ">
        ${backdropHtml}
        ${scrimHtml}

        <!-- Everything below the backdrop sits in one z-index:2 column so
             the footer's margin-top:auto still pushes against the card's
             full height. flex:1 gives it that height. -->
        <div style="position:relative; z-index:2; flex:1; width:100%; display:flex; flex-direction:column; align-items:center;">

        <!-- Header -->
        <div style="font-size:${announce ? 20 : 12}px;text-transform:uppercase;letter-spacing:5px;color:#ffffff;margin-bottom:${hasRoster ? '8px' : leagueBadgeHtml ? '8px' : '12px'};font-weight:700;">
          ${this.escapeHtml(headerText)}
        </div>

        ${leagueBadgeHtml}

        ${middleHtml}

        ${wxHtml}

        ${grow && this.rosterData && Array.isArray(this.rosterData.info) && this.rosterData.info.length
          ? `<div style="margin:2px 0 8px;font-size:13px;font-weight:700;line-height:1.4;color:#fde68a;">${this.rosterData.info.map(t => `<div>${this.escapeHtml(t)}</div>`).join('')}</div>`
          : ''}

        ${grow && this.rosterData && this.rosterData.availHtml ? `<div style="margin:0 0 10px;width:100%;">${this.rosterData.availHtml}</div>` : ''}

        ${grow && this.rosterData && this.rosterData.legend ? `<div style="margin:0 0 10px;width:100%;box-sizing:border-box;padding:7px 12px;border-radius:10px;background:rgba(0,20,60,0.55);border:1px solid rgba(255,255,255,0.25);font-size:12px;font-weight:600;line-height:1.35;color:rgba(255,255,255,0.92);">${String(this.rosterData.legend).split('\n').map((l, i) => `<div style="${i ? 'margin-top:4px;font-size:11px;opacity:0.85;' : ''}">${this.escapeHtml(l)}</div>`).join('')}</div>` : ''}

        ${goalScorerHtml}

        ${playersPlayedHtml}

        ${rosterHtml}

        <!-- Footer -->
        ${pitchCard ? `
        <div style="margin-top:auto;padding-top:6px;padding-right:76px;box-sizing:border-box;display:flex;align-items:center;justify-content:space-between;gap:10px;width:100%;">
          <div style="display:flex;align-items:center;gap:8px;">
            <img src="/images/sponsors/welovejunk.png" style="height:44px;object-fit:contain;" />
            <span style="font-size:10px;letter-spacing:0.5px;color:rgba(255,255,255,0.95);text-transform:uppercase;font-weight:700;text-align:left;">Sponsored by<br/>We Love Junk</span>
          </div>
          <span style="font-size:11px;letter-spacing:2px;color:#f5d442;text-transform:uppercase;font-weight:700;">LIGHTHOUSE ${foundedYear}</span>
        </div>` : `
        <div style="margin-top:auto;padding-top:0;display:flex;align-items:flex-end;justify-content:flex-start;width:100%;">
          <div style="display:flex;flex-direction:column;align-items:flex-start;gap:3px;">
            <div style="display:flex;align-items:center;gap:10px;">
              <img src="/images/sponsors/welovejunk.png" style="height:80px;object-fit:contain;" />
              <span style="font-size:11px;letter-spacing:0.5px;color:rgba(255,255,255,0.95);text-transform:uppercase;font-weight:700;">Sponsored by<br/>We Love Junk</span>
            </div>
            <span style="font-size:11px;letter-spacing:2px;color:#f5d442;text-transform:uppercase;font-weight:700;">LIGHTHOUSE ${foundedYear}</span>
            ${this.teamTagline ? `<span style="font-size:8px;font-style:italic;letter-spacing:0.5px;color:rgba(255,255,255,0.7);">"${this.escapeHtml(this.teamTagline)}"</span>` : ''}
          </div>
        </div>`}

        </div>
      </div>
    `;
    return { html, width: cardWidth, height: cardHeight };
  }

  async _generateImageOnce({ overlayOnly = false } = {}) {
    if (typeof html2canvas === 'undefined') return;

    const { html, width: cardWidth, height: cardHeight } = await this.buildCardHtml({ overlayOnly });
    const wrapper = document.createElement('div');
    wrapper.style.cssText = 'position:fixed;left:-9999px;top:0;z-index:-1;pointer-events:none;';
    wrapper.innerHTML = html;

    document.body.appendChild(wrapper);
    this.hardenGradientsForCapture(wrapper.firstElementChild);

    // Hard timeout (2026-08-22, owner: "the generate image is frozen...
    // it needs to work!") — html2canvas awaits every <img> in the card
    // loading, and a cross-origin logo host with no CORS headers (or one
    // that's just slow) can leave that wait hanging with no error and no
    // built-in timeout, stranding the "Generating image..." placeholder
    // forever. This can't fully replace fixing the actual host (see
    // resolveAssetUrl's logo-proxy allowlist above), but it guarantees
    // the UI always recovers to a visible error + Regenerate instead of
    // hanging silently for any host we haven't allowlisted yet.
    const withTimeout = (promise, ms) => Promise.race([
      promise,
      new Promise((_, reject) => setTimeout(() => reject(new Error(`Image generation timed out after ${ms / 1000}s`)), ms)),
    ]);

    try {
      const canvas = await withTimeout(
        html2canvas(wrapper.firstElementChild, { backgroundColor: null, scale: 2, useCORS: true }),
        15000
      );
      // The overlay build is a pure product — it must not disturb the
      // preview's own base image or restart the beam animation.
      if (overlayOnly) return canvas.toDataURL('image/png');
      // Store base image (card without beam)
      this.cardWidth = cardWidth;
      this.cardHeight = cardHeight;
      const baseImg = new Image();
      baseImg.src = canvas.toDataURL('image/png');
      await new Promise(resolve => { baseImg.onload = resolve; });
      this.baseImage = baseImg;
      this.generatedImageUrl = baseImg.src; // fallback
      this.imageError = false;
      this.imageErrorMessage = null;
      // Start animated preview
      this.startAnimatedPreview();
    } catch (err) {
      // Re-thrown to the generateImage() retry wrapper above — it
      // decides whether to try again or finally surface the error.
      throw err;
    } finally {
      document.body.removeChild(wrapper);
    }
  }

  // ---- Optional photo / video the user supplies ----

  // Anything the browser will decode is fair game; the size ceiling is
  // the real constraint, since the payload is base64'd into a JSON body
  // and nginx caps /api/ (frontend/nginx.conf). Checked here so a coach
  // gets a plain sentence instead of an opaque 413 after a long upload.
  static get MAX_MEDIA_BYTES() { return 45 * 1024 * 1024; }

  _fileToDataUrl(file) {
    return new Promise((resolve, reject) => {
      const reader = new FileReader();
      reader.onloadend = () => resolve(reader.result);
      reader.onerror = () => reject(new Error('Could not read that file'));
      reader.readAsDataURL(file);
    });
  }

  // First real frame of an uploaded video, as a PNG data URL. Seeks a
  // little way in rather than to 0 — the very first frame of a phone
  // clip is often black while exposure settles, which would make the
  // preview look broken when the video itself is fine.
  _videoPosterFrame(dataUrl) {
    return new Promise((resolve, reject) => {
      const video = document.createElement('video');
      video.muted = true;
      video.playsInline = true;
      video.preload = 'metadata';
      const fail = () => reject(new Error('Could not read that video'));
      const timer = setTimeout(fail, 15000);
      video.onerror = () => { clearTimeout(timer); fail(); };
      video.onloadeddata = () => {
        // Guard against a duration of 0/NaN on a stream-ish file.
        const target = (isFinite(video.duration) && video.duration > 0.4) ? 0.3 : 0;
        video.currentTime = target;
      };
      video.onseeked = () => {
        clearTimeout(timer);
        try {
          const cvs = document.createElement('canvas');
          cvs.width = video.videoWidth;
          cvs.height = video.videoHeight;
          cvs.getContext('2d').drawImage(video, 0, 0);
          resolve(cvs.toDataURL('image/png'));
        } catch (err) {
          reject(err);
        }
      };
      video.src = dataUrl;
    });
  }

  async _onMediaPicked(file) {
    if (!file) return;
    if (file.size > SocialPostCard.MAX_MEDIA_BYTES) {
      alert(`That file is ${(file.size / 1024 / 1024).toFixed(1)}MB — the limit is ${SocialPostCard.MAX_MEDIA_BYTES / 1024 / 1024}MB. Try a shorter clip or a smaller photo.`);
      return;
    }
    const isVideo = (file.type || '').startsWith('video/');
    const isImage = (file.type || '').startsWith('image/');
    if (!isVideo && !isImage) {
      alert('Pick a photo or a video.');
      return;
    }
    try {
      const dataUrl = await this._fileToDataUrl(file);
      const posterDataUrl = isVideo ? await this._videoPosterFrame(dataUrl) : null;
      // `file` is kept alongside the data URL on purpose. The data URL is
      // for the on-card preview only; uploads send this File as raw
      // bytes, because base64'ing a phone clip into a JSON body needs
      // several multiples of it in memory and mobile Chrome dies before
      // the request leaves the browser (2026-08-28: "Failed to fetch",
      // with nothing at all in nginx's access log).
      this.userMedia = { kind: isVideo ? 'video' : 'image', dataUrl, posterDataUrl, file, fileName: file.name || '', mimeType: file.type || '' };
    } catch (err) {
      alert(err.message || 'Could not read that file');
      return;
    }
    this._resetPreviewForMediaChange();
  }

  _clearMedia() {
    this.userMedia = null;
    this._resetPreviewForMediaChange();
  }

  // Adding or removing media changes what the card looks like, so the
  // existing preview is stale the moment it happens — drop it, re-render
  // so the placeholder shows, and rebuild.
  _resetPreviewForMediaChange() {
    this._localPreviewWins = true;
    if (this._stopLighthouseAnim) { this._stopLighthouseAnim(); this._stopLighthouseAnim = null; }
    this.animCanvas = null;
    this.baseImage = null;
    this.generatedImageUrl = null;
    this.imageError = false;
    this.imageErrorMessage = null;
    this.render();
    this.generateImage();
  }

  // Run the upload half of publishing and STOP there (2026-08-28) —
  // ffmpeg composites the overlay onto the video and hands back a URL,
  // with no Instagram call. Before this existed the only way to see what
  // the burned-in video actually looked like was to publish it, so
  // "testing" the video path meant putting a test post in front of the
  // club's followers and deleting it afterwards.
  //
  // Deliberately reuses the exact upload the publish flow uses rather
  // than a parallel preview path, so what you approve here is byte-for-
  // byte what would go out.
  async buildMediaPreview(btn) {
    if (!this.userMedia) {
      alert('Attach a photo or video first.');
      return;
    }
    const setLabel = (t) => { if (btn) btn.textContent = t; };
    try {
      // The upload is addressed by post id, so a draft row has to exist.
      // Same create-or-update call Save makes.
      const ptId = this.post?.post_type_id || this.postTypeId;
      if (!ptId) { alert('Post type not loaded yet — try again in a moment.'); return; }
      if (!this.post || !this.post.post_id) {
        setLabel('⏳ Creating draft...');
        const textarea = this.container.querySelector('.spc-caption');
        await this.auth.fetch('/api/social/posts', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({
            match_id: this.matchId,
            team_id: this.teamId,
            post_type_id: ptId,
            caption: textarea ? textarea.value.trim() : '',
            status: 'draft',
          }),
        });
        // Re-read so this.post.post_id is populated for the upload below.
        const res = await this.auth.fetch(`/api/social/match/${this.matchId}/team/${this.teamId}`);
        const data = await res.json();
        if (data.success) {
          this.post = (data.data || []).find(p => p.post_type === this.postTypeName) || this.post;
        }
      }
      if (!this.post || !this.post.post_id) {
        alert('Could not create a draft to attach the media to.');
        return;
      }

      let mediaData = null;      // base64 path (generated card only)
      let overlayData = null;
      let rawBlob = null;        // raw-bytes path (anything the user picked)
      let rawMime = '';
      if (this.userMedia.kind === 'video') {
        setLabel('⏳ Building overlay...');
        // Degrade the same way postNow does. The overlay render depends
        // on html2canvas plus crest fetches over the network, each with
        // its own timeout — and if that's the leg that fails, aborting
        // here would hide whether the upload and ffmpeg composite work
        // at all. Better to build the video without the club layer and
        // say so than to report nothing.
        try {
          overlayData = await this._buildOverlayPng();
        } catch (err) {
          console.warn('[SocialPostCard] overlay build failed; previewing the bare clip:', err);
          this._overlayFailed = err && err.message ? err.message : 'overlay render failed';
        }
        rawBlob = this.userMedia.file;
        rawMime = this.userMedia.mimeType || 'video/mp4';
      } else {
        // A photo is already composited into the card, so what gets
        // uploaded is the rendered card — not the bare photo.
        if (!this.baseImage) {
          setLabel('⏳ Rendering card...');
          await this.generateImage();
          await this.waitForMediaReady(5000);
        }
        if (!this.baseImage) { alert('Card image not ready yet — try again in a moment.'); return; }
        const cvs = document.createElement('canvas');
        cvs.width = this.baseImage.width;
        cvs.height = this.baseImage.height;
        cvs.getContext('2d').drawImage(this.baseImage, 0, 0);
        // The composed card, as bytes rather than a data URL — same
        // reasoning as the video, and it keeps one upload path.
        rawBlob = await new Promise(r => cvs.toBlob(r, 'image/jpeg', 0.92));
        rawMime = 'image/jpeg';
      }

      // The overlay goes first and separately: it's a small PNG, so JSON
      // is fine for it, and the server needs it on disk before the raw
      // upload triggers the composite.
      if (overlayData) {
        setLabel('⏳ Sending overlay...');
        const ovRes = await this._uploadMediaWithProgress(
          this.post.post_id, JSON.stringify({ data: overlayData }), null, '/media-overlay');
        if (!ovRes.ok) {
          console.warn('[SocialPostCard] overlay upload rejected:', ovRes.status, ovRes.text);
          this._overlayFailed = `server rejected the overlay (HTTP ${ovRes.status})`;
        }
      }

      const mb = (rawBlob.size / 1024 / 1024).toFixed(1);
      setLabel(`⏳ Uploading 0% of ${mb}MB`);
      const res = await this._uploadRawWithProgress(
        this.post.post_id,
        rawBlob,
        rawMime,
        (pct) => setLabel(pct >= 100 ? '⏳ Converting on server...' : `⏳ Uploading ${pct}% of ${mb}MB`)
      );
      const text = res.text;
      let data = null;
      try { data = text ? JSON.parse(text) : null; } catch (_) { data = null; }
      if (!res.ok || !data || !data.success) {
        const msg = (data && data.message) ? data.message : `HTTP ${res.status}${text ? `: ${text.slice(0, 200)}` : ''}`;
        alert('Preview build failed: ' + msg);
        return;
      }
      console.log('[SocialPostCard] preview built from a', mb, 'MB payload');
      const out = data.data || {};
      // Cache-bust: the file is written to the same path on every build,
      // so a rebuilt preview would otherwise show the previous attempt.
      const bust = `?t=${Date.now()}`;
      const url = out.video_url ? out.video_url + bust : (out.image_url ? out.image_url + bust : '');
      if (!url) {
        alert('Built, but the server returned no URL.');
        return;
      }
      // Rendered inline rather than window.open'd: this runs in an async
      // callback, long after the click, so a popup blocker would eat it
      // and the button would look broken. The link below IS a direct
      // gesture, so opening full size from there always works.
      this._showPreviewResult(url, !!out.video_url, this._overlayFailed);
      this._overlayFailed = null;
      setLabel('✅ Built');
    } catch (err) {
      alert('Preview build failed: ' + (err.message || err));
    }
  }

  // Media upload with real progress, over XHR rather than fetch.
  //
  // fetch() gives no upload progress at all, and a phone clip base64s
  // into a body of tens of megabytes — so "Uploading..." sits there
  // unchanged for minutes and looks identical to a hang (owner,
  // 2026-08-28: "running build preview but its running for awhile").
  // XHR's upload.onprogress is the only way to tell those two apart.
  //
  // Auth/cache headers mirror auth.js's fetch() rather than routing
  // through it, since that wrapper cannot surface progress. The 401
  // logout side-effect it performs is deliberately NOT copied: a failed
  // media upload should report itself, not sign the coach out mid-post.
  // Raw bytes to /media-raw. `payload` is a File/Blob — XHR streams it
  // straight from disk, so nothing proportional to the video is ever
  // held as a JavaScript string.
  _uploadRawWithProgress(postId, blob, mimeType, onProgress) {
    return new Promise((resolve, reject) => {
      const xhr = new XMLHttpRequest();
      xhr.open('POST', (this.auth.apiBase || '') + `/api/social/posts/${postId}/media-raw`);
      xhr.setRequestHeader('Content-Type', mimeType || 'application/octet-stream');
      if (this.auth.token) xhr.setRequestHeader('Authorization', `Bearer ${this.auth.token}`);
      xhr.upload.onprogress = (e) => {
        if (e.lengthComputable && onProgress) onProgress(Math.round((e.loaded / e.total) * 100));
      };
      xhr.upload.onload = () => { if (onProgress) onProgress(100); };
      xhr.onload = () => resolve({ ok: xhr.status >= 200 && xhr.status < 300, status: xhr.status, text: xhr.responseText });
      xhr.onerror = () => reject(new Error('Upload failed — connection lost or blocked'));
      xhr.send(blob);
    });
  }

  _uploadMediaWithProgress(postId, payload, onProgress, suffix = '/media') {
    return new Promise((resolve, reject) => {
      const xhr = new XMLHttpRequest();
      xhr.open('POST', (this.auth.apiBase || '') + `/api/social/posts/${postId}${suffix}`);
      xhr.setRequestHeader('Content-Type', 'application/json');
      xhr.setRequestHeader('Cache-Control', 'no-store, no-cache, must-revalidate');
      if (this.auth.token) xhr.setRequestHeader('Authorization', `Bearer ${this.auth.token}`);
      xhr.upload.onprogress = (e) => {
        if (!e.lengthComputable || !onProgress) return;
        onProgress(Math.round((e.loaded / e.total) * 100), e.total);
      };
      // Sent in full; the server is now converting. Without this the
      // percentage sticks at 100 through what can be the longest part.
      xhr.upload.onload = () => { if (onProgress) onProgress(100, 0); };
      xhr.onload = () => resolve({ ok: xhr.status >= 200 && xhr.status < 300, status: xhr.status, text: xhr.responseText });
      xhr.onerror = () => reject(new Error('Upload failed — connection lost or blocked'));
      xhr.ontimeout = () => reject(new Error('Upload timed out'));
      xhr.send(payload);
    });
  }

  // Drops the built media in under the action row, replacing whatever a
  // previous build left there. Owned entirely here — render() knows
  // nothing about it, so a re-render simply clears it, which is correct:
  // the result belongs to the media that was attached at the time.
  _showPreviewResult(url, isVideo, overlayError) {
    if (!this.container) return;
    const id = 'spc-preview-result';
    let box = this.container.querySelector('#' + id);
    if (!box) {
      box = document.createElement('div');
      box.id = id;
      box.style.cssText = 'padding:10px 12px; border-top:1px solid rgba(255,255,255,0.12);';
      const actions = this.container.querySelector('.spc-actions');
      if (actions && actions.parentNode) actions.parentNode.insertBefore(box, actions.nextSibling);
      else this.container.appendChild(box);
    }
    const media = isVideo
      ? `<video src="${this.escapeHtml(url)}" controls playsinline style="width:100%; max-width:320px; border-radius:8px; display:block;"></video>`
      : `<img src="${this.escapeHtml(url)}" alt="Built preview" style="width:100%; max-width:320px; border-radius:8px; display:block;">`;
    box.innerHTML = `
      <div style="font-size:0.78em; opacity:0.8; margin-bottom:6px;">
        Built ${isVideo ? 'video' : 'image'} — exactly what Post live would publish. Nothing has been posted.
      </div>
      ${overlayError ? `
        <div style="font-size:0.78em; color:#fca5a5; margin-bottom:6px;">
          ⚠️ The club text/crest layer failed to render, so this clip has no overlay on it.
          The upload and video conversion worked. Reason: ${this.escapeHtml(overlayError)}
        </div>` : ''}
      ${media}
      <a href="${this.escapeHtml(url)}" target="_blank" rel="noopener"
         style="display:inline-block; margin-top:6px; font-size:0.78em; color:#93c5fd;">Open full size ↗</a>`;
    box.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  // The transparent text/crest layer ffmpeg burns onto an uploaded
  // video. Same card, same content, no background of its own.
  async _buildOverlayPng() {
    return this._generateImageOnce({ overlayOnly: true });
  }

  // Where the lighthouse stands on this card, as LighthouseBeam.animate
  // options for a 2x canvas of w × h. The default — full size, lower
  // right — suits the cards whose lower right is empty. On the pitch
  // card that corner is the right back (owner, 2026-09-19: "fix the
  // lighthouse covering the right back's name"), so there it shrinks to
  // stand in the bench/footer band under the pitch, which keeps its
  // right-hand side clear for it (see buildImagePitch and the footer).
  // Game Center's live card asks the same question, so the page, the
  // preview and the posted clip all agree.
  beamOptions(w, h) {
    // The tower's digits are the section's founding year, same as the
    // footer line (club_sections.founded_year via the match).
    const year = Number((this.matchContext || {}).section_founded_year) || 1893;
    if (!(this.postTypeName === 'starters_bench' && this.hasPitch())) return { year };
    const scale = 1.3;
    return { year, scale, lhX: w - 92, lhY: h - 40 - 150 * scale };
  }

  startAnimatedPreview() {
    if (this._stopLighthouseAnim) this._stopLighthouseAnim();
    const imageArea = this.container.querySelector('#spc-image-area');
    if (!imageArea) return;

    // Create canvas at 2x for sharpness, displayed at 1x
    const dpr = 2;
    const cvs = document.createElement('canvas');
    cvs.width = this.cardWidth * dpr;
    cvs.height = this.cardHeight * dpr;
    cvs.style.width = '100%';
    cvs.style.maxWidth = this.cardWidth + 'px';
    cvs.style.height = 'auto';
    cvs.style.display = 'block';
    cvs.style.borderRadius = '4px';
    this.animCanvas = cvs;

    imageArea.className = 'spc-image';
    imageArea.innerHTML = '';
    imageArea.appendChild(cvs);

    // Preserve startTime across re-renders so the beam angle never jumps.
    if (!this.animStartTime) this.animStartTime = performance.now();

    // Shared lighthouse-with-rotating-beam artwork (2026-08-22, owner:
    // "use the one from the socials section of site. its better") — same
    // module game-lineup.js's live views now use, so there's exactly one
    // drawing of this graphic instead of two drifting copies.
    this._stopLighthouseAnim = window.LighthouseBeam.animate(cvs, {
      startTime: this.animStartTime,
      // owner, 2026-08-22: "you need to time the beam so the post time
      // shown matches the 360 arc of beam to it matches" — the posted
      // clip (see postNow() below) is recorded off THIS canvas, so the
      // rotation has to divide the recording length evenly or the video
      // stops part-way through a sweep and jumps when Instagram loops it.
      // A period that doesn't divide cleanly was the original bug; one
      // that merely got slower (the earlier 40s pass) made it worse. Both
      // numbers now come off LighthouseBeam, where the relationship
      // between them is spelled out.
      rotPeriodSec: this.beamRotationSeconds(),
      ...this.beamOptions(cvs.width, cvs.height),
      onFrame: (ctx, w, h) => {
        if (this.baseImage) ctx.drawImage(this.baseImage, 0, 0, w, h);
      },
    }).stop;
  }


  async downloadVideo() {
    if (!this.animCanvas) return;
    const cvs = this.animCanvas;
    const stream = cvs.captureStream(30); // 30fps
    const recorder = new MediaRecorder(stream, {
      mimeType: MediaRecorder.isTypeSupported('video/webm;codecs=vp9') ? 'video/webm;codecs=vp9' : 'video/webm'
    });
    const chunks = [];
    recorder.ondataavailable = (e) => { if (e.data.size > 0) chunks.push(e.data); };
    return new Promise((resolve) => {
      recorder.onstop = () => {
        const blob = new Blob(chunks, { type: recorder.mimeType });
        const url = URL.createObjectURL(blob);
        const a = document.createElement('a');
        a.href = url;
        a.download = `lighthouse_${this.postTypeName || 'post'}.webm`;
        a.click();
        URL.revokeObjectURL(url);
        resolve();
      };
      recorder.start();
      // Whole number of beam rotations — seamless when Instagram loops it
      setTimeout(() => recorder.stop(), this.postClipSeconds() * 1000);
    });
  }

  // `large` is the Game Announcement card: no roster under it, so the
  // crests, names and date take the room (owner, 2026-09-19: "make text
  // bigger on game announcement").
  buildImageMatchup(homeName, awayName, dateStr, timeStr, venue, homeLogo, awayLogo, homeAccolades, awayAccolades, large = false) {
    const z = large
      ? { logo: 112, name: 20, nameMax: 200, vs: 28, vsPad: 44, when: 19, venue: 16, acc: 12, accMax: 210 }
      : { logo: 72, name: 13, nameMax: 140, vs: 18, vsPad: 30, when: 12, venue: 12, acc: 9, accMax: 160 };
    homeAccolades = homeAccolades || [];
    awayAccolades = awayAccolades || [];
    const homeLogoHtml = this.buildLogoInnerHtml(homeLogo);
    const awayLogoHtml = this.buildLogoInnerHtml(awayLogo);

    const buildAccoladeHtml = (accolades) => {
      if (!accolades.length) return '';
      const items = accolades.map(a =>
        `<div style="display:flex;align-items:center;gap:3px;justify-content:center;">
          <span style="font-size:${z.acc}px;">🏆</span>
          <span>${this.escapeHtml(a.accolade)}</span>
        </div>`
      ).join('');
      return `
        <div style="margin-top:4px;flex-shrink:0;padding:4px 8px;background:linear-gradient(135deg,rgba(245,212,66,0.15),rgba(255,215,0,0.08));border:1px solid rgba(245,212,66,0.3);border-radius:6px;max-width:${z.accMax}px;">
          <div style="font-size:${z.acc}px;letter-spacing:0.5px;color:rgba(245,212,66,0.9);line-height:1.4;text-align:center;">
            ${items}
          </div>
        </div>`;
    };

    const isHomeOurs = String(this.matchContext.home_team_id) === String(this.teamId);
    const isAwayOurs = String(this.matchContext.away_team_id) === String(this.teamId);

    // Replace "SC" with "⚽ Club" for our team name display
    const formatName = (name) => name.replace(/\bSc$/i, '⚽ Club');

    return `
      <div style="display:flex;align-items:flex-start;justify-content:center;gap:16px;margin-bottom:20px;width:100%;">
        <div style="flex:1;display:flex;flex-direction:column;align-items:center;gap:8px;">
          <div style="width:${z.logo}px;height:${z.logo}px;display:flex;align-items:center;justify-content:center;background:rgba(255,255,255,0.12);border-radius:12px;border:1px solid rgba(255,255,255,0.18);padding:4px;box-sizing:border-box;">${homeLogoHtml}</div>
          <div style="font-size:${z.name}px;font-weight:${large ? 800 : 700};max-width:${z.nameMax}px;line-height:1.2;text-transform:uppercase;letter-spacing:0.5px;">${this.escapeHtml(formatName(homeName))}</div>
          ${buildAccoladeHtml(homeAccolades)}
        </div>
        <div style="flex-shrink:0;padding-top:${z.vsPad}px;">
          <div style="font-size:${z.vs}px;font-weight:800;color:rgba(255,255,255,0.3);letter-spacing:2px;">VS</div>
        </div>
        <div style="flex:1;display:flex;flex-direction:column;align-items:center;gap:8px;">
          <div style="width:${z.logo}px;height:${z.logo}px;display:flex;align-items:center;justify-content:center;background:rgba(255,255,255,0.12);border-radius:12px;border:1px solid rgba(255,255,255,0.18);padding:4px;box-sizing:border-box;">${awayLogoHtml}</div>
          <div style="font-size:${z.name}px;font-weight:${large ? 800 : 700};max-width:${z.nameMax}px;line-height:1.2;text-transform:uppercase;letter-spacing:0.5px;">${this.escapeHtml(formatName(awayName))}</div>
          ${buildAccoladeHtml(awayAccolades)}
        </div>
      </div>
      <div style="height:1px;min-height:1px;flex-shrink:0;background:linear-gradient(90deg,transparent,rgba(255,255,255,0.15),transparent);width:80%;margin:0 auto 10px;"></div>
      <div style="display:flex;flex-direction:column;align-items:center;gap:${large ? 6 : 3}px;font-size:${z.when}px;${large ? "font-weight:700;color:#ffffff;" : "color:rgba(255,255,255,0.75);"}">
        <div style="display:flex;flex-wrap:wrap;justify-content:center;gap:4px 16px;">
          ${dateStr ? `<span>📅 ${this.escapeHtml(dateStr)}</span>` : ''}
          ${timeStr ? `<span>⏰ ${this.escapeHtml(timeStr)}</span>` : ''}
        </div>
        ${venue ? `<div style="text-align:center;line-height:1.3;max-width:90%;font-size:${z.venue}px;${large ? "font-weight:600;color:rgba(255,255,255,0.9);" : ""}">📍 ${this.escapeHtml(venue)}</div>` : ''}
      </div>
    `;
  }

  buildImageScore(homeName, awayName, m, homeLogo, awayLogo) {
    const hs = m.home_team_score ?? m.home_score ?? '?';
    const as = m.away_team_score ?? m.away_score ?? '?';
    const homeLogoHtml = this.buildLogoInnerHtml(homeLogo);
    const awayLogoHtml = this.buildLogoInnerHtml(awayLogo);
    return `
      <div style="display:flex;align-items:center;justify-content:center;gap:20px;margin-bottom:20px;width:100%;">
        <div style="flex:1;display:flex;flex-direction:column;align-items:center;gap:8px;">
          <div style="width:72px;height:72px;display:flex;align-items:center;justify-content:center;background:rgba(255,255,255,0.12);border-radius:12px;border:1px solid rgba(255,255,255,0.18);padding:4px;box-sizing:border-box;">${homeLogoHtml}</div>
          <div style="font-size:13px;font-weight:700;max-width:130px;line-height:1.2;text-transform:uppercase;letter-spacing:0.5px;">${this.escapeHtml(homeName)}</div>
        </div>
        <div style="flex-shrink:0;text-align:center;">
          <div style="font-size:48px;font-weight:800;letter-spacing:4px;color:#ffffff;">${this.escapeHtml(String(hs))} - ${this.escapeHtml(String(as))}</div>
        </div>
        <div style="flex:1;display:flex;flex-direction:column;align-items:center;gap:8px;">
          <div style="width:72px;height:72px;display:flex;align-items:center;justify-content:center;background:rgba(255,255,255,0.12);border-radius:12px;border:1px solid rgba(255,255,255,0.18);padding:4px;box-sizing:border-box;">${awayLogoHtml}</div>
          <div style="font-size:13px;font-weight:700;max-width:130px;line-height:1.2;text-transform:uppercase;letter-spacing:0.5px;">${this.escapeHtml(awayName)}</div>
        </div>
      </div>
    `;
  }

  // League badge on the post graphic. The two halves come from different
  // places on purpose: `league` is the display wording (ops' own gcal
  // tag when the match has one, the legacy CASA/Delaware-River
  // derivation when it doesn't), while `logoSrc` is the crest the DB
  // resolved for this match — organizations.logo_url by way of
  // gcal_league_aliases, see leagueCrest.js. Before that it was a hard
  // CASA-or-APSL coin flip in JavaScript, so a match in any other league
  // published branded APSL (2026-08-24, owner: "we already should have
  // them in db").
  //
  // A match the DB gives no crest for renders text-only rather than
  // substituting a default image: an unbranded badge is a cosmetic gap,
  // a wrong league crest on a published Instagram post is not.
  buildLeagueBadge(league, logoSrc, compact) {
    if (!league) return '';
    if (compact) {
      // Small inline badge for lineup / starters & bench
      return `
        <div style="display:flex;align-items:center;justify-content:center;gap:8px;margin-bottom:10px;">
          ${logoSrc ? `<img src="${logoSrc}" style="width:22px;height:22px;object-fit:contain;" />` : ''}
          <span style="font-size:11px;font-weight:700;letter-spacing:1.5px;color:#ffffff;">${this.escapeHtml(league)}</span>
        </div>
      `;
    }
    // Full-size standalone logo + conference text for game_day / post_game
    return `
      <div style="display:flex;flex-direction:column;align-items:center;margin-bottom:8px;gap:4px;">
        ${logoSrc ? `<div style="width:64px;height:64px;display:flex;align-items:center;justify-content:center;background:#ffffff;border-radius:10px;border:1px solid rgba(255,255,255,0.18);">
          <img src="${logoSrc}" style="max-width:52px;max-height:56px;object-fit:contain;" />
        </div>` : ''}
        <span style="font-size:15px;font-weight:700;letter-spacing:2px;color:#ffffff;text-transform:uppercase;">${this.escapeHtml(league)}</span>
      </div>
    `;
  }

  buildVenueString(m) {
    // Full street address (owner: "on all views show address of game") —
    // venue_location is EventController's free-text fallback (the linked
    // Google Calendar event's location, same source the My page already
    // shows) for matches with no structured `venues` table row, which is
    // most scraped/informal league games. Prefer it outright: it's
    // already a complete address, so appending the structured fields
    // below would just duplicate it.
    if (m.venue_location) return m.venue_location;
    const parts = [];
    if (m.venue_name) parts.push(this.titleCase(m.venue_name));
    if (m.venue_address) parts.push(this.titleCase(m.venue_address));
    if (m.venue_city || m.venue_state) {
      let loc = '';
      if (m.venue_city) loc += this.titleCase(m.venue_city);
      if (m.venue_state) loc += (loc ? ', ' : '') + m.venue_state.toUpperCase();
      if (m.venue_zip) loc += ' ' + m.venue_zip;
      parts.push(loc);
    }
    return parts.join(' \u2022 ');
  }

  titleCase(str) {
    if (!str) return '';
    // Skip words that are already all-caps (abbreviations like SC, FC, NJ, PA, USA)
    // Skip words with internal caps (McDonald, McAnally)
    const skip = /^(of|or|in|at|to|by|an|a)$/i;
    return str.replace(/\b\w+/g, w => {
      if (skip.test(w)) return w.toLowerCase();
      if (w === w.toUpperCase() && w.length <= 4) return w;         // SC, FC, NJ, PA
      if (w !== w.toLowerCase() && w !== w.toUpperCase()) return w;  // McAnally, DeJong
      return w.charAt(0).toUpperCase() + w.slice(1).toLowerCase();
    });
  }

  getGameDayLabel(rawDate) {
    if (!rawDate) return 'MATCH PREVIEW';
    const match = this.parseMatchDisplayDate(rawDate);
    if (!match) return 'MATCH PREVIEW';
    const now = new Date();
    const today = new Date(now.getFullYear(), now.getMonth(), now.getDate());
    const matchDay = new Date(match.getFullYear(), match.getMonth(), match.getDate());
    const diffDays = Math.round((matchDay - today) / (1000 * 60 * 60 * 24));
    if (diffDays <= 0) return 'GAME DAY';
    if (diffDays === 1) return 'TOMORROW';
    const dayName = match.toLocaleDateString('en-US', { weekday: 'long' }).toUpperCase();
    return `THIS ${dayName}`;
  }

  parseMatchDisplayDate(rawDate) {
    if (!rawDate) return null;
    const s = String(rawDate).trim();

    // Feed timestamps are sometimes tagged +00 but represent local kickoff wall-clock time.
    // For display, keep the same clock time users expect to see.
    if (/(?:Z|\+00(?::?00)?)$/i.test(s)) {
      const m = s.match(/^(\d{4})-(\d{2})-(\d{2})[ T](\d{2}):(\d{2})(?::(\d{2}))?/);
      if (m) {
        const d = new Date(
          Number(m[1]),
          Number(m[2]) - 1,
          Number(m[3]),
          Number(m[4]),
          Number(m[5]),
          Number(m[6] || 0)
        );
        if (!isNaN(d)) return d;
      }
    }

    const d = new Date(s);
    return isNaN(d) ? null : d;
  }

  async waitForMediaReady(timeoutMs = 4000) {
    const start = Date.now();
    while ((Date.now() - start) < timeoutMs) {
      if (this.animCanvas || this.baseImage) return true;
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    return false;
  }

  // Starters & Bench post (2026-08-24, owner: "how come starters & Bench
  // does not have players! like in the lineup view?") — this graphic
  // built no roster block at ALL, so it published as a matchup card with
  // an empty body while the 20-Man Squad post beside it listed everyone.
  //
  // The names were never missing from the data; the zone was. The screen
  // reads `row.zone` off the eligibility lineup, keeps only
  // starter-or-bench as a yes/no in a flat selectedIds Set, and drops
  // which one it was — so the card had no way to split the two even
  // though the whole point of this post type is the split. rosterData
  // .zones (game-day-roster.js) carries it through now.
  //
  // Falls back to the flat SQUAD list when zones are absent, so an older
  // caller that passes only {players, selectedIds} still renders names
  // rather than the blank card this is fixing.
  //
  // Starters print like a team sheet: keeper first, then shirt numbers
  // ascending, then anyone with no number alphabetically. The number is
  // usually absent in practice — the pitch graphic's 1-11 are position
  // ids, not jersey numbers, and players merged in from the eligibility
  // endpoint carry no jersey at all — so the last-name tiebreak is the
  // rule that actually does the work here, with the numbers taking over
  // for squads that have them. Bench is straight alphabetical by last
  // name, matching the player lineup view's "so no one gets mad" rule:
  // there is no fairness case for ranking a bench, least of all on a
  // public post.
  // The zone split and its ordering, lifted out of buildImageStartersBench
  // so the result graphic prints the same lineup the pre-match post does
  // rather than a second, subtly different sort. Returns null when the
  // screen passed no zones — an older caller, or a match whose lineup was
  // never set — which each caller reads as its own kind of "fall back".
  getZoneLineup() {
    if (!this.rosterData || !this.rosterData.players || !this.rosterData.selectedIds) return null;
    const zones = this.rosterData.zones;
    if (!zones || !zones.size) return null;

    const selectedIds = this.rosterData.selectedIds;
    const inZone = (z) => this.rosterData.players.filter(p =>
      selectedIds.has(p.playerId) && zones.get(String(p.playerId)) === z);

    const byLastName = (a, b) =>
      String(a.lastName || '').toLowerCase().localeCompare(String(b.lastName || '').toLowerCase());
    const teamSheetOrder = (a, b) => {
      if (!!a.isKeeper !== !!b.isKeeper) return a.isKeeper ? -1 : 1;
      const na = parseInt(a.jerseyNumber, 10), nb = parseInt(b.jerseyNumber, 10);
      if (!isNaN(na) && !isNaN(nb) && na !== nb) return na - nb;
      if (!isNaN(na) !== !isNaN(nb)) return isNaN(na) ? 1 : -1;
      return byLastName(a, b);
    };

    return {
      starters: inZone('starter').sort(teamSheetOrder),
      bench: inZone('bench').sort(byLastName),
    };
  }

  // The Starters & Bench heading; a game where everyone plays hands its
  // own title in rosterData.title (game-center.js, mig 516).
  startersBenchTitle() {
    const title = this.rosterData && this.rosterData.title;
    return title ? String(title).toUpperCase() : 'STARTERS & BENCH';
  }

  typeLabel() {
    const title = this.postTypeName === 'starters_bench' && this.rosterData && this.rosterData.title;
    return title || this.postTypeLabel || this.postTypeName;
  }

  // "STARTING XI" only when the format IS eleven a side — a 7v7 or 9v9
  // youth sheet says "STARTING 7" / "STARTING 9" (rosterData.fieldSize,
  // from teams.field_size via game-center.js; absent = XI).
  startersLabel(upper = true) {
    const n = Number(this.rosterData && this.rosterData.fieldSize) || 11;
    const label = n === 11 ? 'Starting XI' : `Starting ${n}`;
    return upper ? label.toUpperCase() : label;
  }

  // rosterData.pitch (game-center.js _buildRosterData): the formation's
  // rows top-down, each an array of {number, name}, with null standing
  // for the halfway line. Game Center's live copy of the card may add
  // removeId / badgeHtml to a token (tap-to-remove, RSVP pill); the
  // rosterData it hands the post never carries them. Absent from older callers and from a lineup
  // with an unplaced starter — both keep the name list.
  hasPitch() {
    const pitch = this.rosterData && this.rosterData.pitch;
    return Array.isArray(pitch) && pitch.some(row => row && row.length);
  }

  // One-row matchup for the pitch card: crest, name, VS, name, crest,
  // then date/time/venue on a line of their own.
  buildImageMatchupCompact(homeName, awayName, dateStr, timeStr, venue, homeLogo, awayLogo) {
    const formatName = (name) => name.replace(/\bSc$/i, '⚽ Club');
    const logo = (src) => `<div style="width:54px;height:54px;flex-shrink:0;display:flex;align-items:center;justify-content:center;background:rgba(255,255,255,0.12);border-radius:9px;border:1px solid rgba(255,255,255,0.18);padding:3px;box-sizing:border-box;">${this.buildLogoInnerHtml(src)}</div>`;
    const name = (n, align) => `<div style="flex:1;min-width:0;font-size:16px;font-weight:800;line-height:1.15;text-transform:uppercase;letter-spacing:0.5px;text-align:${align};">${this.escapeHtml(formatName(n))}</div>`;
    const when = [dateStr && `📅 ${this.escapeHtml(dateStr)}`, timeStr && `⏰ ${this.escapeHtml(timeStr)}`, venue && `📍 ${this.escapeHtml(venue)}`].filter(Boolean).join(' &nbsp; ');
    return `
      <div style="display:flex;align-items:center;justify-content:center;gap:10px;width:100%;margin-bottom:6px;">
        ${logo(homeLogo)}${name(homeName, 'left')}
        <div style="flex-shrink:0;font-size:17px;font-weight:800;color:#f5d442;letter-spacing:2px;">VS</div>
        ${name(awayName, 'right')}${logo(awayLogo)}
      </div>
      ${when ? `<div style="font-size:15px;font-weight:600;line-height:1.3;color:rgba(255,255,255,0.95);margin-bottom:8px;">${when}</div>` : ''}
    `;
  }

  // The pitch itself, the same picture Game Center shows under the
  // Starters & Bench pill (owner, 2026-09-19: that graphic "should be
  // what goes out to insta... names too small to read. so are numbers of
  // positions"). Bled to the card's side edges — negative margin over the
  // card padding — so the full 540 goes to names; sized down one notch
  // for the five-row shapes so the bench still fits under it.
  buildImagePitch(bench, crestSrc) {
    const pitch = this.rosterData.pitch;
    // Shared positions (Game Center, mig 763): a sharer is drawn under
    // its starter, so it leaves the substitutes list; split squad paints
    // every 2nd as Squad B and prints the swap times.
    const split = this.rosterData.split || null;
    const shared = this.rosterData.sharedIds || new Set();
    const benchAll = bench;
    bench = bench.filter(p => !shared.has(String(p.playerId)));
    // Rows with chips in them: the halfway row (null) and a midline
    // shape's empty spacer row take no chip height, so neither counts
    // toward the one-notch-down sizing.
    const tall = pitch.filter(r => r && r.length).length >= 5;
    const chip = tall ? 34 : 44;
    // Five across leaves ~100px a name; 16px breaks a long first name mid-word there.
    const nameSize = tall ? 14 : pitch.some(row => row && row.length >= 5) ? 15 : 16;
    // A back four at 128px a chip spans the whole card, which puts the
    // full backs on the touchline; owner 2026-09-29: "show a narrower
    // formation for the full backs" — rows of four (and five) get a
    // tighter cap so the line pulls in from the edges.
    // token.gap (FIELD_SIZES 0 / GAP_POS): an empty column, same flex
    // width as a chip, so an asymmetric row holds a chip off-center.
    // Live card: each player is a BOX — number + name on top, Made / Need /
    // Projected inside, border in the player's colour (green made, yellow
    // on pace, red short) — owner 11/18 "make a 'box' to put the info in …
    // practice accountability … front and center … so players know where
    // they and others stand".  The post keeps the circles.
    const boxes = !!(this.rosterData && this.rosterData.live) && pitch.some(r => r && r.some(t => t && t.boxColor));
    // The name wears the total's colour too (owner 11/18 "if player number is
    // green then name should be green. if num is red then name red. same with yellow").
    const box = (t, n, extra) => {
      const c = /^#[0-9a-f]{6}$/i.test(t.boxColor || '') ? t.boxColor : 'rgba(255,255,255,0.6)';
      return `
      <div ${t.removeId != null ? `data-lineup-remove-starter="${this.escapeHtml(String(t.removeId))}" title="Move ${this.escapeHtml(t.name)}" ` : t.benchMoveId != null ? `data-lineup-remove-bench="${this.escapeHtml(String(t.benchMoveId))}" title="Move ${this.escapeHtml(t.name)}" ` : this._fillAttr(t)}style="flex:1 1 0;min-width:0;max-width:${n >= 5 ? 100 : n === 4 ? 112 : 132}px;${extra}display:flex;flex-direction:column;align-items:stretch;gap:2px;box-sizing:border-box;padding:4px 4px 5px;border-radius:8px;border:2px solid ${c};background:rgba(0,20,60,0.55);${t.removeId != null || t.benchMoveId != null || t.fillPosId != null ? 'cursor:pointer;' : ''}">
        <div style="display:flex;align-items:center;justify-content:center;gap:4px;min-width:0;">
          ${String(t.number == null ? '' : t.number) !== '' ? `<span style="flex:0 0 auto;min-width:20px;height:20px;padding:0 3px;box-sizing:border-box;border-radius:5px;background:${t.name ? '#1d4ed8' : 'rgba(255,255,255,0.3)'};color:#facc15;font-weight:800;font-size:13px;line-height:20px;text-align:center;">${this.escapeHtml(String(t.number))}</span>` : ''}
          <span style="font-size:${t.name ? this._nameFit(this._cardName(t.name, t.lastName), this._slotW(t, n, true) - 12 - (String(t.number == null ? '' : t.number) !== '' ? 24 : 0), Math.min(nameSize, 13), 800) : Math.min(nameSize, 13)}px;font-weight:800;line-height:1.1;color:#fff;white-space:nowrap;min-width:0;${t.boxColor ? `color:${c};` : (t.name && t.nameStyle ? t.nameStyle : '')}">${t.name ? this.escapeHtml(this._cardName(t.name, t.lastName)) : '—'}</span>
        </div>
        ${t.noteHtml || ''}
        ${(t.subs || []).map((sub, k) => `<div ${sub.moveId != null ? `data-lineup-remove-bench="${this.escapeHtml(String(sub.moveId))}" title="Move ${this.escapeHtml(sub.name)}" ` : this._tapAttr(sub.tapPersonId)}style="font-size:${this._nameFit(this._cardName(sub.name, sub.lastName), this._slotW(t, n, true) - 12 - (nameSize - 4), nameSize - 4, 700)}px;font-weight:700;line-height:1.1;text-align:center;white-space:nowrap;margin-top:2px;padding-top:2px;border-top:1px solid rgba(255,255,255,0.2);${sub.style || ''}color:${split && k === 0 ? '#fdba74' : 'rgba(255,255,255,0.85)'};${sub.moveId != null ? 'cursor:pointer;' : ''}"><span style="opacity:0.7;font-size:0.85em;">${k + 2}</span> ${this.escapeHtml(this._cardName(sub.name, sub.lastName))}</div>${sub.noteHtml || ''}`).join('')}
        ${t.badgeHtml || ''}
      </div>`;
    };
    const token = (t, n = 0, extra = '') => t.gap
      ? `<div aria-hidden="true" style="flex:1 1 0;min-width:0;max-width:${n >= 5 ? 96 : n === 4 ? 100 : 128}px;"></div>`
      : boxes ? box(t, n, extra) : `
      <div ${t.removeId != null ? `data-lineup-remove-starter="${this.escapeHtml(String(t.removeId))}" title="Move ${this.escapeHtml(t.name)}" ` : this._fillAttr(t)}style="flex:1 1 0;min-width:0;max-width:${n >= 5 ? 96 : n === 4 ? 100 : 128}px;${extra}display:flex;flex-direction:column;align-items:center;gap:3px;${t.removeId != null || t.fillPosId != null ? 'cursor:pointer;' : ''}">
        <div style="width:${chip}px;height:${chip}px;border-radius:50%;border:2px solid #fff;box-sizing:border-box;background:${t.name ? '#1d4ed8' : 'rgba(255,255,255,0.3)'};color:${t.name ? '#facc15' : '#fff'};font-weight:800;font-size:${tall ? 17 : 22}px;line-height:${chip - 4}px;text-align:center;">${this.escapeHtml(String(t.number))}</div>
        <div style="font-size:${t.name ? this._nameFit(this._cardName(t.name, t.lastName), this._slotW(t, n, false), nameSize, 700) : nameSize}px;font-weight:700;line-height:1.12;color:#fff;text-align:center;white-space:nowrap;max-width:100%;${t.name && t.nameStyle ? t.nameStyle : ''}">${t.name ? this.escapeHtml(this._cardName(t.name, t.lastName)) : '—'}</div>
        ${t.noteHtml || ''}
        ${(t.subs || []).map((sub, k) => `<div ${sub.moveId != null ? `data-lineup-remove-bench="${this.escapeHtml(String(sub.moveId))}" title="Move ${this.escapeHtml(sub.name)}" ` : this._tapAttr(sub.tapPersonId)}style="font-size:${this._nameFit(this._cardName(sub.name, sub.lastName), this._slotW(t, n, false) - (nameSize - 3), nameSize - 3, 700)}px;font-weight:700;line-height:1.1;text-align:center;white-space:nowrap;max-width:100%;${sub.style || ''}color:${split && k === 0 ? '#fdba74' : 'rgba(255,255,255,0.8)'};${sub.moveId != null ? 'cursor:pointer;' : ''}"><span style="opacity:0.7;font-size:0.85em;">${k + 2}</span> ${this.escapeHtml(this._cardName(sub.name, sub.lastName))}</div>${sub.noteHtml || ''}`).join('')}
        ${t.badgeHtml || ''}
      </div>`;
    const line = '<div style="flex:1;height:2px;background:rgba(255,255,255,0.35);"></div>';
    const crestCircle = (mt = 0) => `
      <div style="width:40px;height:40px;border-radius:50%;flex-shrink:0;box-sizing:border-box;border:2px solid rgba(255,255,255,0.5);${crestSrc ? 'background:#ffffff;' : ''}display:flex;align-items:center;justify-content:center;${mt ? `margin-top:${mt}px;` : ''}">
        ${crestSrc ? `<img src="${crestSrc}" style="max-width:28px;max-height:28px;object-fit:contain;" />` : ''}
      </div>`;
    const halfway = `
      <div style="display:flex;align-items:center;gap:8px;">
        ${line}
        ${crestCircle()}
        ${line}
      </div>`;
    // token.wide (FIELD_SIZES wideIds): the edge chip's auto margin
    // soaks up the row's spare width, pushing the 2 and 3 out to the
    // sidelines (owner 2026-10-19: "move the 2 and 3 wider to
    // sideline").
    //
    // A tokens.halfway row (FIELD_SIZES halfwayOn) stands ON the line:
    // the line paints behind the chip row at chip height, and the crest
    // keeps its center-circle spot as a flex item between the two middle
    // chips (the back-three wing backs, 3 and 2, since 11/6). Even-length
    // rows only; an odd row has a chip dead center.
    // token.narrow (FIELD_SIZES narrowIds, 4-2-3-1 narrow): a tighter
    // chip cap so the 7 and 11 tuck in beside the 10 (owner 2026-11-05).
    // token.lift (FIELD_SIZES chipLifts): that one chip drawn N px higher
    // (negative = lower); row.lift does the same for a whole row.
    // token.inset (chipInsets): a wide chip held N px off its touchline.
    // token.wideMax (FIELD_SIZES wideMax): a wide chip's width cap, so it sits
    // ON the touchline instead of centred in a 128px slot (5-4-1 wing backs, 12/04).
    const pitchRow = (row) => {
      const items = row.map((t, i) => token(t, row.length,
        (t.narrow ? 'max-width:78px;' : '') + (t.wideMax ? `max-width:${t.wideMax}px;` : '') + (t.lift ? `transform:translateY(${-t.lift}px);` : '') +
        (!t.wide ? '' : i === 0 ? `margin-right:auto;${t.inset ? `margin-left:${t.inset}px;` : ''}`
          : i === row.length - 1 ? `margin-left:auto;${t.inset ? `margin-right:${t.inset}px;` : ''}` : '')));
      if (row.halfway && row.length % 2 === 0) items.splice(row.length / 2, 0, crestCircle(chip / 2 - 20));
      const flexRow = `<div style="position:relative;display:flex;justify-content:center;align-items:flex-start;gap:6px;${row.lift ? `transform:translateY(${-row.lift}px);` : ''}">${items.join('')}</div>`;
      if (!row.halfway) return flexRow;
      return `
        <div style="position:relative;">
          <div style="position:absolute;left:0;right:0;top:${chip / 2 - 1}px;height:2px;background:rgba(255,255,255,0.35);"></div>
          ${flexRow}
        </div>`;
    };
    // Game Center's live card heads the band with the totals, so a
    // lineup one short says "10 STARTERS" (squadCounts); the post only
    // names the substitutes.
    const counts = this.squadCounts(pitch.flat().filter(t => t && t.name).length, benchAll.length);
    // Live card: "11 STARTERS" green (owner 11/18 "x starters should be green").
    const bandLabel = counts ? `<span style="color:#4ade80;">${counts.starters}</span> · ${counts.subs}` : 'SUBSTITUTES';
    const splitHtml = split ? `
      <div style="margin-top:8px;width:100%;padding-right:76px;box-sizing:border-box;">
        <span style="font-size:13px;letter-spacing:3px;font-weight:700;"><span style="color:#f5d442;">${this.escapeHtml((split.band || '').split('·')[0].trim())}</span>${(split.band || '').includes('·') ? ` · <span style="color:#fdba74;">${this.escapeHtml(split.band.split('·').slice(1).join('·').trim())}</span>` : ''}</span>
        ${split.times ? `<div style="font-size:14px;font-weight:600;line-height:1.3;color:rgba(255,255,255,0.9);margin-top:2px;">${this.escapeHtml(split.times)}</div>` : ''}
      </div>` : '';
    // Subs get the same box as the starters on the live card (owner 11/18
    // "subs need a box. no response does not. not going does not. alternate
    // does not … only box players should show stats the others are just names").
    const benchBoxes = boxes && bench.some(p => p.boxColor);
    const benchList = !bench.length ? ''
      : benchBoxes
        ? `<div style="display:flex;flex-wrap:wrap;justify-content:center;gap:6px;margin-top:4px;">${bench.map(p => box({
            name: this._cardName(`${p.firstName} ${p.lastName}`.trim(), p.lastName), number: p.jerseyNumber || '', noteHtml: p.noteHtml, boxColor: p.boxColor,
            nameStyle: p.nameStyle, benchMoveId: this.rosterData && this.rosterData.editing ? p.playerId : null, tapPersonId: p.tapPersonId,
          }, 5, 'flex:0 0 100px;')).join('')}</div>`
        : `<div style="font-size:16px;font-weight:700;line-height:1.3;color:rgba(255,255,255,0.95);margin-top:2px;">${bench.map(p => this.benchName(p)).join(', ')}</div>`;
    const benchHtml = (bench.length || counts) ? `
      <div style="margin-top:8px;width:100%;padding-right:76px;box-sizing:border-box;">
        <span style="font-size:13px;letter-spacing:3px;color:#f5d442;font-weight:700;">${bandLabel}</span>
        ${benchList}
      </div>` : '';
    return `
      <div style="position:relative;flex:1;min-height:0;align-self:stretch;margin:0 -28px;padding:10px 6px;box-sizing:border-box;background:#15803d;border-top:2px solid rgba(255,255,255,0.35);border-bottom:2px solid rgba(255,255,255,0.35);display:flex;flex-direction:column;justify-content:space-between;">
        ${pitch.map(row => row ? pitchRow(row) : halfway).join('')}
        ${this.formationPickerHtml()}
      </div>
      ${splitHtml}
      ${benchHtml}
      ${this.rsvpOutHtml()}
    `;
  }

  // Names on the card never split onto two lines (owner 12/04 "dont split on 2
  // lines. adjust the format elsewhere"): a name too wide for its chip gets a
  // smaller font, just enough to fit, measured at the card's own font; 9px floor.
  _nameFit(text, width, size, weight) {
    if (typeof document === 'undefined' || !document.createElement || !text) return size;
    const ctx = SocialPostCard._nameCtx || (SocialPostCard._nameCtx = document.createElement('canvas').getContext('2d'));
    if (!ctx) return size;
    ctx.font = `${weight} ${size}px -apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,sans-serif`;
    const w = ctx.measureText(text).width;
    return w <= width ? size : Math.max(9, Math.floor(size * width / w * 10) / 10);
  }

  // A pitch chip's width: its row's share of the grass's 528px (540 card − 6px
  // padding a side, 6px gaps), capped like the chip's own max-width.
  _slotW(t, n, box) {
    const cap = t.narrow ? 78 : t.wideMax ? t.wideMax
      : box ? (n >= 5 ? 100 : n === 4 ? 112 : 132) : (n >= 5 ? 96 : n === 4 ? 100 : 128);
    const k = Math.max(1, n);
    return Math.min(cap, (528 - 6 * (k - 1)) / k);
  }

  // Names on the card: last name only (owner 12/04 "just use last name anyway lol.
  // if there is conflict with same last name as a member then use first initial too"
  // · "or whatever is needed to differentiate a min").  Two people on the card with
  // the same last name get the fewest first-name letters that tell them apart
  // ("J. Smith" / "Jo. Smith"); the full name when even that ties.
  _cardName(full, lastName) {
    full = (full || '').trim();
    const last = (lastName || '').trim();
    if (!full || !last || !full.endsWith(last)) return full;
    const first = full.slice(0, full.length - last.length).trim();
    if (!first) return last;
    const others = this._cardNamePeers().filter(o => o.last.toLowerCase() === last.toLowerCase()
      && o.full.toLowerCase() !== full.toLowerCase()).map(o => o.first.toLowerCase());
    if (!others.length) return last;
    const f = first.toLowerCase();
    for (let k = 1; k < first.length; k++) {
      if (!others.some(o => o.startsWith(f.slice(0, k)))) return `${first.slice(0, k)}. ${last}`;
    }
    return full;
  }

  // Everyone the card names (pitch + squad list), worked out once per rosterData.
  _cardNamePeers() {
    const rd = this.rosterData || {};
    if (this._peersFor === rd) return this._peers;
    const seen = new Map();
    const add = (full, last) => {
      full = (full || '').trim(); last = (last || '').trim();
      if (!full || !last || !full.endsWith(last)) return;
      seen.set(full.toLowerCase(), { full, last, first: full.slice(0, full.length - last.length).trim() });
    };
    (rd.players || []).forEach(p => add(p.name || `${p.firstName || ''} ${p.lastName || ''}`, p.lastName));
    (rd.pitch || []).forEach(r => (r || []).forEach(t => t && add(t.name, t.lastName)));
    // + No response / Not going / … under the card (owner 12/04 "do the no response and not going lists too")
    (rd.rsvpOut || []).forEach(r => (r.names || []).forEach((n, i) => add(n, r.lastNames && r.lastNames[i])));
    this._peersFor = rd; this._peers = [...seen.values()];
    return this._peers;
  }

  // 📐 Formation dropdown in the grass's bottom-right corner — Game Center's
  // live card while a coach edits (rosterData.formationPicker); never the post.
  formationPickerHtml() {
    const fp = this.rosterData && this.rosterData.live && this.rosterData.formationPicker;
    if (!fp || !Array.isArray(fp.options) || fp.options.length < 2) return '';
    return `<select data-lineup-formation-select title="Formation"
        style="position:absolute;right:6px;bottom:6px;z-index:2;font-size:13px;font-weight:800;padding:3px 4px;border-radius:5px;border:1px solid rgba(255,255,255,0.6);background:rgba(0,20,60,0.75);color:#fff;cursor:pointer;">
        ${fp.options.map(f => `<option value="${this.escapeHtml(f)}" ${f === fp.current ? 'selected' : ''}>📐 ${this.escapeHtml((fp.labels && fp.labels[f]) || f)}</option>`).join('')}
      </select>`;
  }

  // An empty pitch spot on Game Center's live card while editing: a tap asks
  // who plays there (owner 11/18 graphic-first).  Never on the post.
  _fillAttr(t) {
    return t && t.fillPosId != null ? `data-lineup-fill-pos="${this.escapeHtml(String(t.fillPosId))}" title="Who plays #${this.escapeHtml(String(t.number))}?" ` : this._tapAttr(t && t.tapPersonId);
  }

  // Every name on Game Center's live card opens the ONE player sheet (📇
  // Contact, remind, Activity …) for staff when it isn't a lineup move (owner
  // 11/20 "i can't click suhaylah and angel to remind them!" → "all names
  // need to be cickable" → "its more than just seting linuep").  Game Center
  // passes tapPersonId only for viewers who may (EventScreen._cardTapAttr's
  // rule); EventScreen's click handler opens the sheet.
  _tapAttr(personId) {
    return personId ? `data-ec-tap-person="${this.escapeHtml(String(personId))}" role="button" ` : '';
  }

  // Under the substitutes on Game Center's live card only (never the post):
  // – No response (n) / ✗ Not going (n) with the names (owner 11/18).
  rsvpOutHtml() {
    const rd = this.rosterData;
    if (!(rd && rd.live && Array.isArray(rd.rsvpOut) && rd.rsvpOut.length)) return '';
    // Names in their heading's colour too (owner 11/18 "can we make names that color too").
    return rd.rsvpOut.map(r => { const c = /^#[0-9a-f]{6}$/i.test(r.color || '') ? r.color : '#f5d442'; return `
      <div style="margin-top:8px;width:100%;padding-right:76px;box-sizing:border-box;">
        <span style="font-size:13px;letter-spacing:3px;color:${c};font-weight:700;text-transform:uppercase;">${this.escapeHtml(r.label)}</span>
        <div style="font-size:14px;font-weight:600;line-height:1.3;color:${c};margin-top:2px;">${r.names.map((n, i) => rd.editing && r.ids && r.ids[i] != null
          ? `<span data-lineup-remove-bench="${this.escapeHtml(String(r.ids[i]))}" title="Move ${this.escapeHtml(n)}" style="cursor:pointer;">${this.escapeHtml(this._cardName(n, r.lastNames && r.lastNames[i]))}</span>`
          : r.pids && r.pids[i] ? `<span ${this._tapAttr(r.pids[i])}>${this.escapeHtml(this._cardName(n, r.lastNames && r.lastNames[i]))}</span>` : this.escapeHtml(this._cardName(n, r.lastNames && r.lastNames[i]))).map(h => `<span style="white-space:nowrap;">${h}</span>`).join(', ')}</div>
      </div>`; }).join('');
  }

  // Head counts for Game Center's live card (owner 2026-10-06: "show me
  // totals on graphic 11 starters but show 10 starters etc if only 10 and
  // same for bench 9 bench or 7 bench etc ... use substitues").  null on
  // the post, and on a game where everyone plays (rosterData.title).
  squadCounts(nStarters, nSubs) {
    if (!(this.rosterData && this.rosterData.live) || this.rosterData.title) return null;
    return { starters: `${nStarters} ${nStarters === 1 ? 'STARTER' : 'STARTERS'}`,
             subs: `${nSubs} ${nSubs === 1 ? 'SUBSTITUTE' : 'SUBSTITUTES'}` };
  }

  // A bench name in the CSV.  On Game Center's live card
  // (rosterData.editing, 2026-09-26) it is tappable — the move sheet —
  // the same way a filled pitch chip is; the post never carries the hook.
  // nameStyle is the live card's too (Game Center colours a name by
  // starter eligibility) and is likewise never set on the post.
  benchName(p) {
    return `<span style="white-space:nowrap;">${this._benchNameInner(p)}</span>`;
  }

  _benchNameInner(p) {
    const name = this.escapeHtml(this._cardName(`${p.firstName} ${p.lastName}`.trim(), p.lastName));
    const style = p.nameStyle || '';
    // Game Center's live note (A:1 P:1 practices, Dues:52 for admins) — never on the post.
    const note = p.noteHtml ? ` <span style="display:inline-block;vertical-align:middle;">${p.noteHtml}</span>` : '';
    if (!(this.rosterData && this.rosterData.editing)) {
      const tap = this._tapAttr(p.tapPersonId);
      return (style || tap ? `<span ${tap}${style ? `style="${style}"` : ''}>${name}</span>` : name) + note;
    }
    return `<span data-lineup-remove-bench="${this.escapeHtml(String(p.playerId))}" title="Move ${name}" style="cursor:pointer;${style}">${name}</span>${note}`;
  }

  buildImageStartersBench(crestSrc) {
    if (this.hasPitch()) {
      const lineup = this.getZoneLineup();
      return this.buildImagePitch(lineup ? lineup.bench : [], crestSrc);
    }
    const lineup = this.getZoneLineup();
    // No pitch yet (nobody Going on an everyone-plays youth game): the live
    // card still lists – No response / ✗ Not going (owner 11/20 "the kids all
    // star games need to work like others … it shold look like men").
    if (!lineup) {
      if (!this.rosterData || !this.rosterData.players || !this.rosterData.selectedIds) return this.rsvpOutHtml();
      return this.buildImageRoster() + this.rsvpOutHtml();
    }
    const { starters, bench } = lineup;
    if (starters.length === 0 && bench.length === 0) return this.rsvpOutHtml();
    const counts = this.squadCounts(starters.length, bench.length);

    const section = (title, list) => list.length ? `
      <div style="text-align:left;">
        <div style="font-size:12px;text-transform:uppercase;letter-spacing:3px;color:#f5d442;margin-bottom:6px;font-weight:700;">${title}</div>
        ${list.map(p => this.buildImagePlayerRow(p)).join('')}
      </div>` : '';

    return `
      <div style="height:1px;min-height:1px;flex-shrink:0;background:linear-gradient(90deg,transparent,rgba(255,255,255,0.15),transparent);width:80%;margin:12px auto;"></div>
      <div style="display:grid;grid-template-columns:1fr 1fr;gap:0 16px;width:100%;">
        ${section(counts ? counts.starters : this.startersLabel(), starters)}
        ${section(counts ? counts.subs : 'SUBSTITUTES', bench)}
      </div>
      ${this.rsvpOutHtml()}
    `;
  }

  // Splits the "players who played" box into starters and bench. The
  // auto-fill in load() writes recorded starter/sub_listed events with
  // "--- Subs ---" between the groups; a bare "---" or "--- Bench ---"
  // typed by hand reads the same.
  static LINEUP_SPLIT_RE = /^-{2,}\s*(?:subs?|bench)?\s*-*$/i;

  // Lineup block on the result graphic (2026-08-27, owner: "i would like
  // to be able to put a lineup on the match result page. to show who
  // actually started and was available on bench").
  //
  // Three sources, most match-accurate first:
  //   1. The box WITH a separator — recorded starter/sub_listed events for
  //      this match, which the owner can correct by hand before posting.
  //      What was recorded against the match beats what the Game Day
  //      screen happens to have selected now, which is why this wins.
  //   2. The box with NO separator — a flat hand-typed list. Printed as
  //      SQUAD exactly as it was before this change; there is no split to
  //      show and inventing one would be a guess.
  //   3. rosterData.zones — the same lineup the Starters & Bench post
  //      publishes, so the pre-match and result posts agree whenever
  //      nothing was recorded against the match.
  //
  // Returns {html, rows}. `rows` is the taller column, which the caller
  // needs to size the card: a flat 20-name list is 10 rows but a starting
  // XI is 11 plus a heading, and the old fixed 640px clipped the bottom.
  buildImagePostGameLineup() {
    const empty = { html: '', rows: 0 };

    const nameRow = (n) => `<div style="font-size:14px;font-weight:600;color:rgba(255,255,255,0.95);line-height:1.6;">${this.escapeHtml(n)}</div>`;
    const section = (title, rowsHtml, n) => n ? `
      <div style="text-align:left;">
        <div style="font-size:12px;text-transform:uppercase;letter-spacing:2px;color:#f5d442;font-weight:700;margin-bottom:5px;">${title}</div>
        ${rowsHtml}
      </div>` : '';
    const split = (startersHtml, nStarters, benchHtml, nBench) => ({
      html: `
        <div style="width:100%;margin-bottom:12px;">
          <div style="display:grid;grid-template-columns:1fr 1fr;gap:0 12px;width:100%;">
            ${section(this.startersLabel(false), startersHtml, nStarters)}
            ${section('Bench', benchHtml, nBench)}
          </div>
        </div>`,
      rows: Math.max(nStarters, nBench) + 1,
    });

    const text = (this.playersPlayedText || '').trim();
    if (text) {
      const lines = text.split('\n').map(s => s.trim()).filter(Boolean);
      const sep = lines.findIndex(l => SocialPostCard.LINEUP_SPLIT_RE.test(l));
      if (sep >= 0) {
        const starters = lines.slice(0, sep);
        const bench = lines.slice(sep + 1);
        if (!starters.length && !bench.length) return empty;
        return split(starters.map(nameRow).join(''), starters.length,
                     bench.map(nameRow).join(''), bench.length);
      }
      // Flat list — two columns down the middle, as before.
      const mid = Math.ceil(lines.length / 2);
      const left = lines.slice(0, mid);
      const right = lines.slice(mid);
      const rowsHtml = left.map((n, i) => nameRow(n) + (right[i] ? nameRow(right[i]) : '<div></div>')).join('');
      return {
        html: `
        <div style="width:100%;text-align:left;margin-bottom:12px;">
          <div style="font-size:12px;text-transform:uppercase;letter-spacing:2px;color:#f5d442;font-weight:700;margin-bottom:5px;">👥 Squad</div>
          <div style="display:grid;grid-template-columns:1fr 1fr;gap:1px 12px;width:100%;">${rowsHtml}</div>
        </div>`,
        rows: mid + 1,
      };
    }

    const lineup = this.getZoneLineup();
    if (!lineup) return empty;
    const { starters, bench } = lineup;
    if (!starters.length && !bench.length) return empty;
    // buildImagePlayerRow here, not nameRow: the zone path has the real
    // player objects, so it keeps shirt numbers and the GK tag.
    return split(starters.map(p => this.buildImagePlayerRow(p)).join(''), starters.length,
                 bench.map(p => this.buildImagePlayerRow(p)).join(''), bench.length);
  }

  // One "#7 Name GK" line, shared by both roster blocks so the two post
  // types can never drift apart on jersey/keeper formatting.
  buildImagePlayerRow(p) {
    const jersey = p.jerseyNumber ? `<span style="color:#ffffff;font-weight:700;font-size:0.9em;min-width:24px;display:inline-block;">#${p.jerseyNumber}</span>` : '';
    const gk = p.isKeeper ? ' <span style="font-size:0.7em;background:rgba(255,255,255,0.15);color:#ffffff;padding:0 4px;border-radius:3px;font-weight:700;">GK</span>' : '';
    return `<div style="display:flex;align-items:center;gap:6px;font-size:14px;font-weight:600;line-height:1.3;padding:1px 0;color:rgba(255,255,255,0.95);">${jersey}<span${p.nameStyle ? ` style="${p.nameStyle}"` : ''}>${this.escapeHtml(p.firstName)} ${this.escapeHtml(p.lastName)}</span>${gk}${p.noteHtml || ''}</div>`;
  }

  buildImageRoster() {
    if (!this.rosterData || !this.rosterData.players || !this.rosterData.selectedIds) return '';
    const players = this.rosterData.players;
    const selectedIds = this.rosterData.selectedIds;
    const selected = players.filter(p => selectedIds.has(p.playerId));
    if (selected.length === 0) return '';

    const rows = selected.map(p => this.buildImagePlayerRow(p)).join('');

    return `
      <div style="height:1px;min-height:1px;flex-shrink:0;background:linear-gradient(90deg,transparent,rgba(255,255,255,0.15),transparent);width:80%;margin:12px auto;"></div>
      <div style="font-size:12px;text-transform:uppercase;letter-spacing:3px;color:#ffffff;margin-bottom:8px;font-weight:700;">SQUAD</div>
      <div style="display:grid;grid-template-columns:1fr 1fr;gap:2px 16px;text-align:left;width:100%;">
        ${rows}
      </div>
    `;
  }

  attachListeners() {
    const collabRow = this.container.querySelector('.spc-collab');
    if (collabRow && this.collab) collabRow.addEventListener('change', (e) => this.collab.handle(e));
    const mediaInput = this.container.querySelector('.spc-media-input');
    if (mediaInput) {
      mediaInput.addEventListener('change', (e) => {
        const file = e.target.files && e.target.files[0];
        // Clear the input first: picking the same file twice in a row
        // fires no change event otherwise, which reads as the button
        // being broken after a coach removes and re-adds the same photo.
        e.target.value = '';
        this._onMediaPicked(file);
      });
    }
    const clearMediaBtn = this.container.querySelector('.spc-btn-clear-media');
    if (clearMediaBtn) clearMediaBtn.addEventListener('click', () => this._clearMedia());

    const textarea = this.container.querySelector('.spc-caption');
    const charCount = this.container.querySelector('.spc-char-num');
    if (textarea && charCount) {
      textarea.addEventListener('input', () => {
        charCount.textContent = textarea.value.length;
      });
    }

    const scorersInput = this.container.querySelector('.spc-scorers');
    if (scorersInput) {
      let scorersRegen = null;
      scorersInput.addEventListener('input', () => {
        this.scorersText = scorersInput.value;
        if (textarea) {
          textarea.value = this.buildCaption();
          if (charCount) charCount.textContent = textarea.value.length;
        }
        // Debounce: regenerate graphic 800ms after user stops typing
        clearTimeout(scorersRegen);
        scorersRegen = setTimeout(() => {
          this.generateImage();
        }, 800);
      });
    }

    const playersPlayedInput = this.container.querySelector('.spc-players-played');
    if (playersPlayedInput) {
      let playersRegen = null;
      playersPlayedInput.addEventListener('input', () => {
        this.playersPlayedText = playersPlayedInput.value;
        clearTimeout(playersRegen);
        playersRegen = setTimeout(() => {
          this.generateImage();
        }, 800);
      });
    }

    const regenBtn = this.container.querySelector('.spc-btn-regen');
    if (regenBtn) {
      regenBtn.addEventListener('click', (e) => {
        e.stopPropagation();
        const ta = this.container.querySelector('.spc-caption');
        const cc = this.container.querySelector('.spc-char-num');
        if (ta) {
          ta.value = this.buildCaption();
          if (cc) cc.textContent = ta.value.length;
        }
        this.generateImage();
      });
    }

    const saveBtn = this.container.querySelector('.spc-btn-save');
    if (saveBtn) {
      saveBtn.addEventListener('click', (e) => {
        e.stopPropagation();
        this.saveCaption();
      });
    }

    const reopenBtn = this.container.querySelector('.spc-btn-reopen');
    if (reopenBtn) {
      reopenBtn.addEventListener('click', (e) => {
        e.stopPropagation();
        this._reopenPost(reopenBtn);
      });
    }

    const postBtn = this.container.querySelector('.spc-btn-post');
    if (postBtn) {
      postBtn.addEventListener('click', (e) => {
        e.stopPropagation();
        this.postNow();
      });
    }

    const schedBtn = this.container.querySelector('.spc-btn-schedule');
    if (schedBtn) {
      schedBtn.addEventListener('click', (e) => {
        e.stopPropagation();
        this.schedule();
      });
    }

    const previewMediaBtn = this.container.querySelector('.spc-btn-preview-media');
    if (previewMediaBtn) {
      previewMediaBtn.addEventListener('click', async (e) => {
        e.stopPropagation();
        previewMediaBtn.disabled = true;
        await this.buildMediaPreview(previewMediaBtn);
        previewMediaBtn.disabled = false;
        previewMediaBtn.textContent = '🎬 Build preview';
      });
    }

    const dlBtn = this.container.querySelector('.spc-btn-download-video');
    if (dlBtn) {
      dlBtn.addEventListener('click', async (e) => {
        e.stopPropagation();
        dlBtn.disabled = true;
        dlBtn.textContent = `⏳ Recording ${this.postClipSeconds()}s...`;
        await this.downloadVideo();
        dlBtn.textContent = '📹 Download Video';
        dlBtn.disabled = false;
      });
    }
  }

  saveCaption() {
    const textarea = this.container.querySelector('.spc-caption');
    if (!textarea) return;
    const caption = this.normalizeLegacyCaptionText(this.normalizeLegacyCaptionVenue(this.normalizeLegacyCaptionTime(textarea.value.trim())));
    const ptId = this.post?.post_type_id || this.postTypeId;
    if (!ptId) return;

    this.saving = true;
    const saveBtn = this.container.querySelector('.spc-btn-save');
    if (saveBtn) { saveBtn.disabled = true; saveBtn.textContent = '⏳ Saving...'; }

    this.auth.fetch('/api/social/posts', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        match_id: this.matchId,
        team_id: this.teamId,
        post_type_id: ptId,
        caption: caption,
        status: this.post?.status || 'draft'
      })
    }).then(r => r.json()).then(data => {
      this.saving = false;
      if (data.success) {
        if (saveBtn) { saveBtn.textContent = '✅ Saved!'; }
        setTimeout(() => { if (saveBtn) saveBtn.textContent = '💾 Save'; saveBtn.disabled = false; }, 1500);
      } else {
        if (saveBtn) { saveBtn.textContent = '❌ Error'; saveBtn.disabled = false; }
      }
    }).catch(() => {
      this.saving = false;
      if (saveBtn) { saveBtn.textContent = '❌ Error'; saveBtn.disabled = false; }
    });
  }

  async postNow() {
    if (!this.post || !this.post.post_id) return;
    if (!confirm('Post this to Instagram now?')) return;

    const postBtn = this.container.querySelector('.spc-btn-post');
    // Name the wait: recording is real-time, so at 30s a bare "Recording
    // video..." looks like the button has hung.
    // Name the wait accurately: an uploaded video skips the recorder
    // entirely, so promising a 30s recording there is just a lie the
    // coach sits through wondering what's happening.
    if (postBtn) {
      postBtn.disabled = true;
      postBtn.textContent = (this.userMedia && this.userMedia.kind === 'video')
        ? '⏳ Preparing your video...'
        : `⏳ Recording ${this.postClipSeconds()}s video...`;
    }

    try {
      // Persist the visible caption before publish so the post text matches the preview.
      const textarea = this.container.querySelector('.spc-caption');
      const currentCaption = this.normalizeLegacyCaptionText(this.normalizeLegacyCaptionVenue(this.normalizeLegacyCaptionTime(textarea ? textarea.value.trim() : (this.post?.caption || ''))));
      const ptId = this.post?.post_type_id || this.postTypeId;
      if (ptId && currentCaption) {
        await this.auth.fetch('/api/social/posts', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({
            match_id: this.matchId,
            team_id: this.teamId,
            post_type_id: ptId,
            caption: currentCaption,
            status: this.post?.status || 'draft'
          })
        });
      }

      let mediaData;
      let overlayData = null;

      // An uploaded VIDEO never goes through the beam recorder below —
      // there'd be nothing to record, since the card preview is only
      // showing its poster frame. Send the raw video plus a transparent
      // overlay PNG and let ffmpeg burn one onto the other server-side
      // (SocialController::handleUploadMedia), which is also the only
      // way the coach's actual footage survives at full quality.
      if (this.userMedia && this.userMedia.kind === 'video') {
        if (postBtn) postBtn.textContent = '⏳ Building overlay...';
        try {
          overlayData = await this._buildOverlayPng();
        } catch (err) {
          console.warn('[SocialPostCard] overlay build failed, posting the video bare:', err);
        }
        mediaData = this.userMedia.dataUrl;
      }

      // If preview media is not ready yet, try generating it now.
      if (!mediaData && !this.animCanvas && !this.baseImage) {
        if (postBtn) postBtn.textContent = '⏳ Generating preview...';
        await this.generateImage();
        await this.waitForMediaReady(5000);
      }

      if (mediaData) {
        // Already have it — an uploaded video, handled above.
      } else if (this.animCanvas) {
        // Record a compact WebM clip to keep upload payload under proxy limits.
        mediaData = await this.recordAnimClip();
      } else if (this.baseImage) {
        // Fallback: static image
        const tmpCvs = document.createElement('canvas');
        tmpCvs.width = this.baseImage.width;
        tmpCvs.height = this.baseImage.height;
        tmpCvs.getContext('2d').drawImage(this.baseImage, 0, 0);
        mediaData = tmpCvs.toDataURL('image/png');
      }

      const hasExistingMedia = !!(this.post && this.post.image_url);
      if (!mediaData && !hasExistingMedia) {
        alert('No media generated yet. Please wait a moment and try again.');
        if (postBtn) { postBtn.disabled = false; postBtn.textContent = this.postButtonLabel(); }
        return;
      }

      // Step 1: Upload media to backend if we produced fresh media.
      if (mediaData) {
        if (postBtn) postBtn.textContent = '⏳ Uploading...';
        const uploadRes = await this.auth.fetch(`/api/social/posts/${this.post.post_id}/media`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(overlayData ? { data: mediaData, overlay: overlayData } : { data: mediaData })
        });
        const uploadText = await uploadRes.text();
        let uploadData = null;
        try {
          uploadData = uploadText ? JSON.parse(uploadText) : null;
        } catch (_) {
          uploadData = null;
        }
        if (!uploadRes.ok || !uploadData || !uploadData.success) {
          const uploadMsg = (uploadData && uploadData.message)
            ? uploadData.message
            : `HTTP ${uploadRes.status}${uploadText ? `: ${uploadText.slice(0, 200)}` : ''}`;
          alert('Upload failed: ' + uploadMsg);
          return;
        }
      }

      // Step 2: Publish to Instagram
      if (postBtn) postBtn.textContent = '⏳ Publishing to Instagram...';
      const pubRes = await this.auth.fetch(`/api/social/posts/${this.post.post_id}/publish`, {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(this.collab ? this.collab.body() : {}),
      });
      const pubText = await pubRes.text();
      let pubData = null;
      try {
        pubData = pubText ? JSON.parse(pubText) : null;
      } catch (_) {
        pubData = null;
      }
      if (!pubRes.ok || !pubData) {
        const pubMsg = `HTTP ${pubRes.status}${pubText ? `: ${pubText.slice(0, 200)}` : ''}`;
        alert('Publish failed: ' + pubMsg);
        return;
      }
      if (pubData.success) {
        alert('Posted to Instagram! 🎉');
        this.load();
      } else {
        alert('Publish failed: ' + pubData.message);
      }
    } catch (err) {
      alert('Error: ' + err.message);
    } finally {
      if (postBtn) { postBtn.disabled = false; postBtn.textContent = this.postButtonLabel(); }
    }
  }

  // The beam clip off the animated canvas — what 🚀 Post live uploads, and what the
  // public game card hands the auto posts (screens/game-card.js, mig 5353).
  // Resolves to a data:video/webm;base64,… URL.
  recordAnimClip() {
    if (!this.animCanvas) return Promise.reject(new Error('No animated card to record'));
    return new Promise((resolve, reject) => {
      const stream = this.animCanvas.captureStream(24);
      const recorder = new MediaRecorder(stream, {
        mimeType: MediaRecorder.isTypeSupported('video/webm;codecs=vp9') ? 'video/webm;codecs=vp9' : 'video/webm',
        // Headroom for the 30s clip (2026-08-24). This whole blob is
        // base64'd into a JSON body, which inflates it by 4/3, and
        // nginx caps /api/ at 10m (frontend/nginx.conf) — at the old
        // 1.2Mbps ceiling a full 30s would land around 6MB encoded,
        // uncomfortably close to that wall. 900kbps keeps the worst
        // case near 4MB. It costs nothing visually: the card is a
        // near-static image with one soft moving gradient, VP9 spends
        // far less than the ceiling on it, and the backend re-encodes
        // to H.264 CRF 23 anyway (SocialController.cpp).
        videoBitsPerSecond: 900000
      });
      const chunks = [];
      recorder.ondataavailable = (e) => { if (e.data.size > 0) chunks.push(e.data); };
      recorder.onstop = () => {
        const blob = new Blob(chunks, { type: recorder.mimeType });
        const reader = new FileReader();
        reader.onloadend = () => resolve(reader.result); // data:video/webm;base64,...
        reader.onerror = () => reject(new Error('Failed to read video'));
        reader.readAsDataURL(blob);
      };
      recorder.onerror = () => reject(new Error('Recording failed'));
      recorder.start();
      // Whole number of beam rotations — see LighthouseBeam.
      // Watch the bitrate above if this ever grows again: the payload
      // is a base64 JSON body and nginx 413s past 10m.
      setTimeout(() => recorder.stop(), this.postClipSeconds() * 1000);
    });
  }

  schedule() {
    const ptId = this.post?.post_type_id || this.postTypeId;
    if (!ptId) return;
    const input = this.container.querySelector('.spc-schedule-input');
    if (!input || !input.value) {
      alert('Pick a date and time first.');
      return;
    }
    const datetime = input.value.replace('T', ' ');

    // Save current caption too
    const textarea = this.container.querySelector('.spc-caption');
    const caption = this.normalizeLegacyCaptionText(this.normalizeLegacyCaptionVenue(this.normalizeLegacyCaptionTime(textarea ? textarea.value.trim() : (this.post?.caption || ''))));

    const schedBtn = this.container.querySelector('.spc-btn-schedule');
    if (schedBtn) { schedBtn.disabled = true; schedBtn.textContent = '⏳ Scheduling...'; }

    this.auth.fetch('/api/social/posts', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        match_id: this.matchId,
        team_id: this.teamId,
        post_type_id: ptId,
        caption: caption,
        status: 'scheduled',
        scheduled_at: datetime + ':00'
      })
    }).then(r => r.json()).then(data => {
      if (data.success) this.load();
      else {
        alert('Failed to schedule: ' + data.message);
        if (schedBtn) { schedBtn.disabled = false; schedBtn.textContent = '📅 Schedule'; }
      }
    });
  }

  toLocalISOString(dateStr) {
    if (!dateStr) return '';
    const d = new Date(dateStr);
    if (isNaN(d)) return '';
    const pad = n => String(n).padStart(2, '0');
    return `${d.getFullYear()}-${pad(d.getMonth()+1)}-${pad(d.getDate())}T${pad(d.getHours())}:${pad(d.getMinutes())}`;
  }

  formatDate(dateStr) {
    if (!dateStr) return '';
    const d = new Date(dateStr);
    return d.toLocaleDateString('en-US', { month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit' });
  }

  normalizeLegacyCaptionText(caption) {
    if (!caption) return caption;
    // Remove standalone "Let's go! 🔥" lines (and variants)
    return String(caption).replace(/^Let's go! ?🔥\s*\n?/mu, '').replace(/\n\nLet's go! ?🔥/gu, '');
  }

  normalizeLegacyCaptionVenue(caption) {
    if (!caption) return caption;
    const m = this.matchContext;
    if (!m) return caption;
    // Build the full venue string (name + address)
    const fullVenue = this.buildVenueString(m);
    if (!fullVenue) return caption;
    // If the 📍 line already contains the full string, nothing to do
    const lines = String(caption).split('\n');
    let replaced = false;
    const updated = lines.map(line => {
      if (!/^\s*📍\s+/u.test(line)) return line;
      if (line.includes(fullVenue)) return line; // already up to date
      // Replace whatever follows 📍 with the full venue string
      replaced = true;
      return line.replace(/^(\s*📍\s+).+$/, `$1${fullVenue}`);
    });
    return replaced ? updated.join('\n') : caption;
  }

  normalizeLegacyCaptionTime(caption) {
    if (!caption) return caption;

    const rawDate = this.matchContext?.event_date || this.matchContext?.date || this.matchContext?.match_date;
    if (!rawDate) return caption;

    const expected = this.parseMatchDisplayDate(rawDate);
    const legacy = new Date(rawDate);
    if (!expected || isNaN(legacy)) return caption;

    const expectedTime = expected.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
    const legacyTime = legacy.toLocaleTimeString([], { hour: 'numeric', minute: '2-digit' });
    if (!expectedTime || !legacyTime || expectedTime === legacyTime) return caption;

    const lines = String(caption).split('\n');
    let replaced = false;
    const updated = lines.map(line => {
      if (/^\s*⏰\s+/u.test(line) && line.includes(legacyTime)) {
        replaced = true;
        return line.replace(legacyTime, expectedTime);
      }
      return line;
    });

    return replaced ? updated.join('\n') : caption;
  }

  escapeHtml(str) {
    if (!str) return '';
    const div = document.createElement('div');
    div.textContent = str;
    return div.innerHTML;
  }
}
