#!/usr/bin/env node
// scripts/auto-game-posts.js — 📸 game posts go to Instagram on their own (migs 5352, 5356, 5366).
//
// Owner 12/04: ⚽ Game Announcement for every team, ⚔️ Starters & Bench for the men (whatever lineup is set).
//   Weekday games (Mon–Fri): one Reel each, 72 h / 24 h before kickoff      → fh_auto_game_posts_due
//   Weekend games (Sat–Sun): ONE carousel — announcements Wednesday noon, men's lineups Friday noon;
//                            a weekend with a single game posts it as a Reel  → fh_auto_game_carousels_due
// Timing + scope = auto_game_post_policies.
//
// No login (owner 12/04 "no login. it should not rely on player or coach etc."): for each due post, headless
// Chrome opens the PUBLIC game card — #card/<match>/<team>/<post> (screens/game-card.js: LineupViewer, the
// pure lineup, the same card a coach posts by hand) — and takes its caption and recorded beam clip.  The clip
// is left beside the post as frontend/images/posts/post_<id>_src.webm and the social_posts row is marked
// scheduled for now; the backend's scheduler (SocialController::checkScheduledMatchPosts, every minute)
// converts it and publishes with the default collaborators.  This script then waits for 'posted'.
// A carousel: the public #carousel/<post>/<match.team,…> page (the 🎞 weekend slideshow's slides) → each
// slide's still stored, its beam clip left as clip_src/clip_pad, social_carousels marked scheduled; the
// scheduler (checkScheduledCarousels) converts and publishes.
// Every try → auto_game_post_runs; a failure → a to-do on the owner's 📸 list.
//
// Usage: node scripts/auto-game-posts.js [--dry-run]
// Timer: systemd/auto-game-posts.timer (every 10 min).  Exits at once when nothing is due.

require('dotenv').config({ path: __dirname + '/../env' });
const fs = require('fs');
const path = require('path');
const { Pool } = require('pg');
const puppeteer = require('puppeteer');

const BASE = (process.env.FH_PUBLIC_BASE_URL || 'https://footballhome.org').replace(/\/$/, '');
const CHROME = process.env.AUTO_POST_CHROME || '/usr/bin/google-chrome';
const MEDIA_DIR = path.join(__dirname, '..', 'frontend', 'images', 'posts');
const OWNER_PERSON_ID = 1;
const dryRun = process.argv.includes('--dry-run');

const pool = new Pool({
  host:     process.env.PGHOST     || 'localhost',
  port:     parseInt(process.env.PGPORT || '5432', 10),
  database: process.env.PGDATABASE || 'footballhome',
  user:     process.env.PGUSER     || 'footballhome_user',
  password: process.env.PGPASSWORD || 'footballhome_pass',
});
const sleep = (ms) => new Promise(r => setTimeout(r, ms));
const log = (...a) => console.log(new Date().toISOString(), ...a);

async function copy(tier) {
  const { rows } = await pool.query(
    "SELECT body FROM message_templates WHERE kind = 'auto_game_post' AND tier = $1 AND is_active", [tier]);
  return rows.length ? rows[0].body : '';
}
const fill = (s, tk) => s.replace(/\{(\w+)\}/g, (m, k) => (tk[k] != null ? String(tk[k]) : m));

// One open to-do per title on the owner's 📸 box.
async function ownerTodo(titleTier, bodyTier, tk) {
  const title = fill(await copy(titleTier), tk).slice(0, 80);
  const body = fill(await copy(bodyTier), tk);
  if (!title || !body) return;
  await pool.query(
    `INSERT INTO person_todos (person_id, title, body, link, category_id)
     SELECT $1, $2, $3, $4, (SELECT id FROM todo_categories WHERE name = 'Instagram auto-posts')
      WHERE NOT EXISTS (SELECT 1 FROM person_todos WHERE person_id = $1 AND done_at IS NULL AND title = $2)`,
    [OWNER_PERSON_ID, title, body, tk.link || null]);
}

// The public card → { caption, clip (Buffer, webm) }.
async function renderCard(browser, row) {
  const page = await browser.newPage();
  try {
    await page.setViewport({ width: 800, height: 1400 });
    await page.goto(`${BASE}/?auto=${Date.now()}#card/${row.match_id}/${row.team_id}/${row.post_type}`,
      { waitUntil: 'networkidle2', timeout: 90000 });
    const st = await page.waitForFunction(
      () => window.__fhCard && ['ready', 'error'].includes(window.__fhCard.state) && window.__fhCard,
      { timeout: 120000 }).then(h => h.jsonValue());
    if (st.state !== 'ready') throw new Error(`card: ${st.error || 'did not draw'}`);
    const data = await page.evaluate(() => window.__fhCard.record());   // the beam clip (one full sweep)
    if (!/^data:video\/webm/.test(data || '')) throw new Error('card: no clip recorded');
    return { caption: st.caption || '', clip: Buffer.from(data.split(',')[1], 'base64') };
  } finally {
    await page.close().catch(() => {});
  }
}

async function postOne(browser, row) {
  const { caption, clip } = await renderCard(browser, row);
  if (clip.length < 20000) throw new Error(`card: clip too small (${clip.length} bytes)`);
  // The post row (the one 📸 Post to Instagram opens, if a coach had one going), held as draft while the
  // clip is written, then handed to the scheduler.
  const { rows: [sp] } = await pool.query(
    `INSERT INTO social_posts (match_id, team_id, post_type_id, platform, caption, status, fh_event_id)
     VALUES ($1, $2, $3, 'instagram', $4, 'draft', $5)
     ON CONFLICT (match_id, team_id, post_type_id, platform)
     DO UPDATE SET caption = EXCLUDED.caption, status = 'draft', error_message = NULL,
                   fh_event_id = COALESCE(social_posts.fh_event_id, EXCLUDED.fh_event_id), updated_at = now()
     WHERE social_posts.status <> 'posted'
     RETURNING id`,
    [row.match_id, row.team_id, row.post_type_id, caption, row.fh_event_id]);
  if (!sp) return 'already posted by hand';
  fs.writeFileSync(path.join(MEDIA_DIR, `post_${sp.id}_src.webm`), clip);
  await pool.query(
    "UPDATE social_posts SET status = 'scheduled', scheduled_at = now(), updated_at = now() WHERE id = $1", [sp.id]);
  // The scheduler runs every minute; converting + Instagram's own processing take a minute or two more.
  const end = Date.now() + 8 * 60 * 1000;
  while (Date.now() < end) {
    await sleep(10000);
    const { rows: [s] } = await pool.query('SELECT status, error_message FROM social_posts WHERE id = $1', [sp.id]);
    if (s.status === 'posted') return `posted (social_posts #${sp.id})`;
    if (s.status === 'error') throw new Error(s.error_message || 'publish failed');
  }
  throw new Error(`social_posts #${sp.id} not published after 8 minutes`);
}

// The public carousel page → { caption, slides: [{ match_id, slideType, still, pad, clip }] }.
async function renderCarousel(browser, car) {
  const page = await browser.newPage();
  try {
    await page.setViewport({ width: 800, height: 1600 });
    const games = car.slides.map(g => `${g.match_id}.${g.team_id}`).join(',');
    await page.goto(`${BASE}/?auto=${Date.now()}#carousel/${car.post_type}/${games}`, { waitUntil: 'networkidle2', timeout: 90000 });
    const st = await page.waitForFunction(
      () => window.__fhCard && ['ready', 'error'].includes(window.__fhCard.state) && window.__fhCard,
      { timeout: 240000 }).then(h => h.jsonValue());
    if (st.state !== 'ready') throw new Error(`carousel: ${st.error || 'did not draw'}`);
    const clips = await page.evaluate(() => window.__fhCard.record());
    return { caption: st.caption || '', slides: st.slides.map((s, i) => ({ ...s, clip: clips[i] || null })) };
  } finally {
    await page.close().catch(() => {});
  }
}

const b64 = (dataUrl) => Buffer.from(String(dataUrl).split(',')[1] || '', 'base64');

async function postCarousel(browser, car) {
  const { caption, slides } = await renderCarousel(browser, car);
  if (slides.length < 2) throw new Error(`carousel: only ${slides.length} slide drew`);
  const { rows: [c] } = await pool.query(
    `INSERT INTO social_carousels (post_type_id, week_start, caption, status)
     VALUES ($1, $2::date, $3, 'draft')
     ON CONFLICT (post_type_id, week_start, platform)
     DO UPDATE SET caption = EXCLUDED.caption, status = 'draft', error_message = NULL, updated_at = now()
     WHERE social_carousels.status NOT IN ('posted', 'publishing', 'scheduled')
     RETURNING id`, [car.post_type_id, car.week_start, caption]);
  if (!c) return 'already posted by hand';
  await pool.query('DELETE FROM social_carousel_slides WHERE carousel_id = $1', [c.id]);
  const stamp = Math.floor(Date.now() / 1000);
  for (let i = 0; i < slides.length; i++) {
    const s = slides[i], pos = i + 1, stem = `carousel_${c.id}_${pos}_${stamp}`;
    fs.writeFileSync(path.join(MEDIA_DIR, `${stem}.jpg`), b64(s.still));
    let clipSrc = null;
    if (s.clip) { clipSrc = `${stem}_src.webm`; fs.writeFileSync(path.join(MEDIA_DIR, clipSrc), b64(s.clip)); }
    await pool.query(
      `INSERT INTO social_carousel_slides (carousel_id, position, match_id, slide_post_type_id, image_path, image_url, clip_src, clip_pad)
       VALUES ($1, $2, $3, (SELECT id FROM social_post_types WHERE name = $4), $5, $6, $7, $8)`,
      [c.id, pos, s.match_id, s.slideType, `${stem}.jpg`, `https://footballhome.org/images/posts/${stem}.jpg`, clipSrc, s.pad || null]);
  }
  await pool.query(
    "UPDATE social_carousels SET status = 'scheduled', scheduled_at = now(), updated_at = now() WHERE id = $1", [c.id]);
  // Converting the clips + Instagram processing every slide take a few minutes.
  const end = Date.now() + 12 * 60 * 1000;
  while (Date.now() < end) {
    await sleep(10000);
    const { rows: [r] } = await pool.query('SELECT status, error_message FROM social_carousels WHERE id = $1', [c.id]);
    if (r.status === 'posted') return { msg: `posted (carousel #${c.id}, ${slides.length} slides)`, id: c.id };
    if (r.status === 'error') throw Object.assign(new Error(r.error_message || 'publish failed'), { carouselId: c.id });
  }
  throw Object.assign(new Error(`carousel #${c.id} not published after 12 minutes`), { carouselId: c.id });
}

// A due single post (weekday game, or the only game of a weekend) with its run + failure to-do.
async function runSingle(browser, row) {
  const { rows: [run] } = await pool.query(
    `INSERT INTO auto_game_post_runs (match_id, team_id, post_type_id, fh_event_id) VALUES ($1,$2,$3,$4) RETURNING id`,
    [row.match_id, row.team_id, row.post_type_id, row.fh_event_id]);
  try {
    const msg = await postOne(browser, row);
    await pool.query('UPDATE auto_game_post_runs SET finished_at = now(), ok = true, message = $2 WHERE id = $1', [run.id, msg]);
    log(`✅ ${row.display_name} — ${row.team_name}: ${msg}`);
  } catch (e) {
    await pool.query('UPDATE auto_game_post_runs SET finished_at = now(), ok = false, message = $2 WHERE id = $1', [run.id, e.message]);
    log(`❌ ${row.display_name} — ${row.team_name}: ${e.message}`);
    const kickoff = new Date(row.kickoff_at).toLocaleString('en-US', { timeZone: 'America/New_York', weekday: 'short', month: 'numeric', day: 'numeric', hour: 'numeric', minute: '2-digit' });
    await ownerTodo('todo_failed_title', 'todo_failed_body', {
      post: row.display_name, team: row.team_name, opponent: row.opponent || '?', kickoff, why: e.message,
      link: `#event/${row.fh_event_id}`,
    });
  }
}

async function runCarousel(browser, car) {
  const sat = new Date(`${car.week_start}T12:00:00`); sat.setDate(sat.getDate() + 5);
  const weekend = sat.toLocaleDateString('en-US', { month: 'short', day: 'numeric' });
  // The weekend's only game: a single Reel (unless it already went out one by one).
  if (car.slides.length === 1) {
    const g = car.slides[0];
    const { rows: done } = await pool.query(
      "SELECT 1 FROM social_posts WHERE match_id = $1 AND team_id = $2 AND post_type_id = $3 AND status = 'posted'",
      [g.match_id, g.team_id, car.post_type_id]);
    if (done.length) {
      await pool.query(
        `INSERT INTO auto_game_post_runs (post_type_id, week_start, finished_at, ok, message) VALUES ($1, $2::date, now(), true, 'only game already posted')`,
        [car.post_type_id, car.week_start]);
      return;
    }
    await runSingle(browser, { ...g, post_type: car.post_type, post_type_id: car.post_type_id, display_name: car.display_name });
    await pool.query(
      `INSERT INTO auto_game_post_runs (post_type_id, week_start, finished_at, ok, message) VALUES ($1, $2::date, now(), true, 'one game → single post')`,
      [car.post_type_id, car.week_start]);
    return;
  }
  const { rows: [run] } = await pool.query(
    `INSERT INTO auto_game_post_runs (post_type_id, week_start) VALUES ($1, $2::date) RETURNING id`,
    [car.post_type_id, car.week_start]);
  try {
    const r = await postCarousel(browser, car);
    const msg = typeof r === 'string' ? r : r.msg;
    await pool.query('UPDATE auto_game_post_runs SET finished_at = now(), ok = true, message = $2, carousel_id = $3 WHERE id = $1',
      [run.id, msg, r.id || null]);
    log(`✅ ${car.display_name} carousel — weekend of ${weekend}: ${msg}`);
  } catch (e) {
    await pool.query('UPDATE auto_game_post_runs SET finished_at = now(), ok = false, message = $2, carousel_id = $3 WHERE id = $1',
      [run.id, e.message, e.carouselId || null]);
    log(`❌ ${car.display_name} carousel — weekend of ${weekend}: ${e.message}`);
    await ownerTodo('todo_carousel_failed_title', 'todo_carousel_failed_body', {
      post: car.display_name, weekend, why: e.message,
      games: car.slides.map(g => `${g.team_name} vs ${g.opponent || '?'}`).join(', '),
      link: `#event/${car.slides[0].fh_event_id}`,
    });
  }
}

(async () => {
  const { rows: due } = await pool.query('SELECT * FROM fh_auto_game_posts_due ORDER BY due_at, kickoff_at');
  const { rows: cars } = await pool.query(
    'SELECT post_type_id, post_type, display_name, week_start::text AS week_start, slides FROM fh_auto_game_carousels_due ORDER BY due_at');
  if (!due.length && !cars.length) { await pool.end(); return; }
  for (const r of due) log(`due: ${r.display_name} — ${r.team_name} vs ${r.opponent || '?'} (kickoff ${r.kickoff_at.toISOString()})`);
  for (const c of cars) log(`due: ${c.display_name} carousel — week of ${c.week_start}: ${c.slides.map(g => `${g.team_name} vs ${g.opponent || '?'}`).join(' · ')}`);
  if (dryRun) { await pool.end(); return; }

  const browser = await puppeteer.launch({
    executablePath: CHROME, headless: true,
    args: ['--no-sandbox', '--autoplay-policy=no-user-gesture-required'],
  });
  try {
    for (const row of due) {
      // Re-check: posted by hand while an earlier one ran?
      const still = await pool.query(
        'SELECT 1 FROM fh_auto_game_posts_due WHERE match_id = $1 AND team_id = $2 AND post_type_id = $3',
        [row.match_id, row.team_id, row.post_type_id]);
      if (!still.rows.length) continue;
      await runSingle(browser, row);
    }
    for (const car of cars) {
      const still = await pool.query(
        'SELECT 1 FROM fh_auto_game_carousels_due WHERE post_type_id = $1 AND week_start = $2::date', [car.post_type_id, car.week_start]);
      if (!still.rows.length) continue;
      await runCarousel(browser, car);
    }
  } finally {
    await browser.close();
    await pool.end();
  }
})().catch(async (e) => { console.error('✗', e); try { await pool.end(); } catch (_) {} process.exit(1); });
