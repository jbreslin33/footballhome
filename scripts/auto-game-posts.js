#!/usr/bin/env node
// scripts/auto-game-posts.js — 📸 game posts go to Instagram on their own (mig 5352).
//
// Owner 12/04: ⚽ Game Announcement 72 h before kickoff for every team, ⚔️ Starters & Bench 24 h before
// kickoff for the men (whatever lineup is set).  Timing + scope = auto_game_post_policies; what is due
// now = fh_auto_game_posts_due.
//
// For each due post: open the game's page in headless Chrome signed in as the owner (its own profile,
// ~/.fh-bot-chrome — a 90-day session), open ☰ → 📸 Post to Instagram and press 🚀 Post live, exactly as a
// coach does: the same graphic (drawn by the page), caption and collaborator ticks.  The page's own
// confirm()/alert() are answered here; the last alert says how it went, and social_posts must read
// 'posted' afterwards.  Every try → auto_game_post_runs; a failure → a to-do on the owner's list.
//
// Signing the bot in: save a magic link minted for yourself (#person → 💬/✉ LINK) as
// ~/.fh-bot-login-link; the next run opens it, keeps the session in the profile and deletes the file.
//
// Usage: node scripts/auto-game-posts.js [--dry-run] [--login-only]
// Timer: systemd/auto-game-posts.timer (every 10 min).  Exits at once when nothing is due.

require('dotenv').config({ path: __dirname + '/../env' });
const fs = require('fs');
const os = require('os');
const path = require('path');
const { Pool } = require('pg');
const puppeteer = require('puppeteer');

const BASE = (process.env.FH_PUBLIC_BASE_URL || 'https://footballhome.org').replace(/\/$/, '');
const CHROME = process.env.AUTO_POST_CHROME || '/usr/bin/google-chrome';
const PROFILE = path.join(os.homedir(), '.fh-bot-chrome');
const LINK_FILE = path.join(os.homedir(), '.fh-bot-login-link');
const OWNER_PERSON_ID = 1;
const dryRun = process.argv.includes('--dry-run');
const loginOnly = process.argv.includes('--login-only');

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

async function signedIn(page) {
  return page.evaluate(async () => {
    const t = localStorage.getItem('token');
    if (!t) return false;
    try {
      const r = await fetch('/api/auth/me', { headers: { Authorization: 'Bearer ' + t } });
      return r.ok;
    } catch (_) { return false; }
  });
}

async function ensureSignedIn(page) {
  await page.goto(`${BASE}/?bot=${Date.now()}#calendar`, { waitUntil: 'networkidle2', timeout: 90000 });
  await sleep(3000);
  if (await signedIn(page)) return true;
  if (!fs.existsSync(LINK_FILE)) return false;
  const link = fs.readFileSync(LINK_FILE, 'utf8').trim();
  fs.unlinkSync(LINK_FILE);   // one use; it is a credential
  if (!/^https:\/\/footballhome\.org\//.test(link)) { log('login link file is not a footballhome.org link — ignored'); return false; }
  log('signing in with the saved magic link');
  await page.goto(link, { waitUntil: 'networkidle2', timeout: 90000 });
  await sleep(6000);
  return signedIn(page);
}

// The page's confirm()/alert(): accept all; remember what they said.
function watchDialogs(page) {
  const said = [];
  page.on('dialog', async (d) => { said.push(d.message()); try { await d.accept(); } catch (_) {} });
  return said;
}

async function waitFor(fn, ms, step = 1000) {
  const end = Date.now() + ms;
  while (Date.now() < end) { const v = await fn(); if (v) return v; await sleep(step); }
  return null;
}

async function postOne(page, said, row) {
  await page.goto(`${BASE}/?bot=${Date.now()}#event/${row.fh_event_id}/${row.post_type}`, { waitUntil: 'networkidle2', timeout: 90000 });
  // ☰ → 📸 Post to Instagram (the button lives in the menu, hidden on the page).
  const opened = await waitFor(() => page.evaluate(() => {
    const b = document.getElementById('gc-post-insta');
    if (!b) return false;
    if (!document.querySelector('#gc-social .spc-btn-post')) b.click();
    return true;
  }), 60000);
  if (!opened) throw new Error('no Post to Instagram button on the game page');
  const ready = await waitFor(() => page.evaluate(() => {
    const b = document.querySelector('#gc-social .spc-btn-post');
    return !!(b && !b.disabled);
  }), 90000);
  if (!ready) throw new Error('the post panel never showed 🚀 Post live');
  // Let the graphic finish drawing (crests, sponsor, beam).
  await sleep(12000);
  for (let attempt = 1; attempt <= 3; attempt++) {
    const before = said.length;
    await page.evaluate(() => {
      const b = document.querySelector('#gc-social .spc-btn-post');
      b.scrollIntoView({ block: 'center' });
      b.click();
    });
    // confirm('Post this to Instagram now?') → video recording → upload → publish → the final alert.
    const last = await waitFor(() => {
      const msgs = said.slice(before).filter(m => !/^Post this to Instagram now\?/.test(m));
      return msgs.length ? msgs[msgs.length - 1] : null;
    }, 6 * 60 * 1000, 2000);
    if (!last) throw new Error('no answer from the page after 6 minutes');
    if (/^No media generated yet/.test(last) && attempt < 3) { await sleep(15000); continue; }
    if (!/^Posted to Instagram/.test(last)) throw new Error(last.slice(0, 300));
    return last;
  }
  throw new Error('the graphic never finished drawing');
}

(async () => {
  const { rows: due } = await pool.query('SELECT * FROM fh_auto_game_posts_due ORDER BY due_at, kickoff_at');
  if (!due.length && !loginOnly) { await pool.end(); return; }
  for (const r of due) log(`due: ${r.display_name} — ${r.team_name} vs ${r.opponent || '?'} (kickoff ${r.kickoff_at.toISOString()})`);
  if (dryRun) { await pool.end(); return; }

  const browser = await puppeteer.launch({
    executablePath: CHROME, headless: true, userDataDir: PROFILE,
    args: ['--no-sandbox', '--autoplay-policy=no-user-gesture-required'],
  });
  try {
    const page = await browser.newPage();
    await page.setViewport({ width: 1280, height: 1800 });
    const said = watchDialogs(page);
    if (!(await ensureSignedIn(page))) {
      log('bot is signed out — waiting for ~/.fh-bot-login-link');
      await ownerTodo('todo_signed_out_title', 'todo_signed_out_body', {});
      return;
    }
    log('signed in');
    if (loginOnly) return;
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
        const msg = await postOne(page, said, row);
        const { rows: chk } = await pool.query(
          "SELECT 1 FROM social_posts WHERE match_id = $1 AND team_id = $2 AND post_type_id = $3 AND status = 'posted'",
          [row.match_id, row.team_id, row.post_type_id]);
        if (!chk.length) throw new Error(`page said "${msg}" but the post is not marked posted`);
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
