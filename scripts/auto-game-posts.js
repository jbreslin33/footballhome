#!/usr/bin/env node
// scripts/auto-game-posts.js — 📸 game posts go to Instagram on their own (migs 5352, 5356).
//
// Owner 12/04: ⚽ Game Announcement 72 h before kickoff for every team, ⚔️ Starters & Bench 24 h before
// kickoff for the men (whatever lineup is set).  Timing + scope = auto_game_post_policies; what is due
// now = fh_auto_game_posts_due.
//
// No login (owner 12/04 "no login. it should not rely on player or coach etc."): for each due post, headless
// Chrome opens the PUBLIC game card — #card/<match>/<team>/<post> (screens/game-card.js: LineupViewer, the
// pure lineup, the same card a coach posts by hand) — and takes its caption and recorded beam clip.  The clip
// is left beside the post as frontend/images/posts/post_<id>_src.webm and the social_posts row is marked
// scheduled for now; the backend's scheduler (SocialController::checkScheduledMatchPosts, every minute)
// converts it and publishes with the default collaborators.  This script then waits for 'posted'.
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

(async () => {
  const { rows: due } = await pool.query('SELECT * FROM fh_auto_game_posts_due ORDER BY due_at, kickoff_at');
  if (!due.length) { await pool.end(); return; }
  for (const r of due) log(`due: ${r.display_name} — ${r.team_name} vs ${r.opponent || '?'} (kickoff ${r.kickoff_at.toISOString()})`);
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
        const kickoff = row.kickoff_at.toLocaleString('en-US', { timeZone: 'America/New_York', weekday: 'short', month: 'numeric', day: 'numeric', hour: 'numeric', minute: '2-digit' });
        await ownerTodo('todo_failed_title', 'todo_failed_body', {
          post: row.display_name, team: row.team_name, opponent: row.opponent || '?', kickoff, why: e.message,
          link: `#event/${row.fh_event_id}`,
        });
      }
    }
  } finally {
    await browser.close();
    await pool.end();
  }
})().catch(async (e) => { console.error('✗', e); try { await pool.end(); } catch (_) {} process.exit(1); });
