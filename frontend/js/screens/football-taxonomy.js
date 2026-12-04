// FootballTaxonomyScreen — #football-taxonomy — ⚽ Football → 🧬 Taxonomy (mig 1810).
//
// Owner 2026-11-24: "show me first the entire taxonomy of football we currently have in db
// and c++ … this should be on a page in footballhome … under football menu".  And why: "we
// need the engine to be aware of all of 'football' and its concepts right? it doesn't mean
// u use it all?"  So this is a reference page with one question per concept — how far does
// it reach?
//
//   📚 named        a game_concepts row
//   🏷 a board job   a tactic_job_kinds row placed by rule 'home' (he keeps his spot)
//   📐 placed       a job with geometry (shared/tactics/TacticGeometry.hpp)
//   ⚙️ played       the game engine runs it by itself (game_engine_acts)
//
// Tabs: 🧠 Concepts (moment → principle → concept) · 🦶 Techniques (the tree) ·
// 📏 Roles, measures, Laws, placement rules · ⚙️ Engine.  Read-only.
//
// ONE system (owner 11/24: "we need them synced taxonomy and engine. also the taxonomy page
// should show the db entry and the c++ class should be viewable with hyperlink to parent
// classes" · "this is a holistic system that feeds off each other"; mig 1812):
//   • tap a concept → its whole database row, what it refines / requires, its board jobs
//     (with the placement class), and every engine behaviour that plays it;
//   • ⚙️ Engine lists every behaviour the engine has (game_engine_behaviours): linked to a
//     concept, real football with no name yet, or a fudge — and what the engine READS;
//   • tap a class name anywhere → the C++ class: its parents (each a link), its children,
//     its comment, the behaviours in it, and the source itself
//     (game_engine_classes / game_engine_sources, refreshed by the backend TaxonomySync on load).
//
// WHERE it lives, on every concept card (owner 11/24: "i need on each concept card wherther
// icons for if used in game, db, engine" · "clicking each one takes you to pertiientn info.
// c++ icon for code right? should take me to code with links to parent and childs"; mig 1827)
// — three chips, lit or dim, the three layers of docs/taxonomy-one-system.md:
//   🗄 DB     the catalogue row                       → the database sheet (owner: "db icon
//             should show me talbe and relationships and normalzation"): the game_concepts
//             table with its key and foreign keys, this row, the rows it points to, and
//             every table that points at it with its rows — GET /taxonomy/db?concept=,
//             read from the Postgres catalogue, so a new table shows by itself
//   🎮 Game   the engine plays it in a match          → the game sheet (owner: "engine
//             ashould talk about and demo how its used … show the players moving and
//             demonstrating the concept in a popup game on a loop" · "the popup game shold
//             run the engine full"): what the engine does with it, and ▶ a popup window on
//             the concept clip viewer (/concept.html?concept=<id>, js/teach/concept.js)
//             that replays each moment a player does it.  The popup asks this page for its
//             words (loop_* rows) by postMessage.
//   ⚙️ C++    there is code for it — a behaviour's class or its board placement class
//                                                     → the class sheet: parents, children, source
// GET /api/tactic-plans/taxonomy (one fetch) + /taxonomy/source for the code.
// Every word is message_templates kind 'taxonomy'; the content is the tables' own.
class FootballTaxonomyScreen extends Screen {
  constructor(navigation, auth) {
    super(navigation, auth);
    this.data = null;
    this.error = false;
    this.tab = 'map';   // 12/03: the map is the front page (mig 5265)
    this.moment = '';       // '' = every moment
    this.reach = 'all';     // all | played | placed | job | named
    this.kind = '';         // '' | behaviour | style | call (game_concepts.kind, mig 5026/5029)
    this.smMoment = '';     // 🔀 State machines: '' | a game_moments code | every
    this.smStatus = 'all';  // all | engine | design
    this.defShow = 'all';   // 🛡 Defending: all | basic | exotic (mig 5117)
    this.defView = 'concepts';   // Concepts → Out of possession: concepts | catalogue | models | beliefs (mig 5119; folded in 11/30)
    this.defModel = null;   // 🛡 Game models: the model shown (null = the first with pieces)
    this.club = null;       // 🏟 Clubs: the club open (game_demo_teams.id)
    this.plClub = null;     // 🏃 Players: the club filter (null = all)
    this.player = null;     // 🏃 Players: { team, shirt } open
    this.playerCache = new Map();   // "team:shirt" → { ratings } (GET /taxonomy/player)
    this.clsTag = '';       // 🧱 Classes: '' = the tree, else a tag (e.g. '9')
    this.clsVs = '';        // 🧱 Classes: the formation we face ('' = any) — vars set against it win (mig 5083)
    this.search = '';
    this.plevel = 'all';    // 📜 Principles: all | general | operational | fundamental | sub | federations
    this.engine = 'all';    // ⚙️ Engine list: all | concept | unnamed | fudge | read | classes
    this.detail = null;     // { type: 'concept' | 'behaviour' | 'class', key } — the open sheet
    this.trail = [];        // sheets behind it (‹ Back)
    this.sourceCache = new Map();
  }

  _t(tier, tokens = {}) { return window.MessageCopy ? MessageCopy.block('taxonomy', tier, tokens) : ''; }

  render() {
    const div = document.createElement('div');
    div.className = 'screen';
    div.innerHTML = `
      <style>
        .tx-wrap { padding: 0; max-width: none; margin: 0; }   /* 11/30 owner: the room it is given, like every page (#finances) */
        .tx-wrap.wide { max-width: none; }
        /* 🔀 State machines: one box per machine, as many across as the screen allows */
        /* 🛡 Defending (mig 5117): the four states across, the rest smaller underneath */
        .df-lead { font-size:1.05rem; font-weight:700; margin:10px 0 6px; }
        .df-four { display:grid; gap:10px; grid-template-columns: repeat(4, minmax(220px, 1fr)); align-items:start; margin-top:8px; }
        .df-rest { display:grid; gap:10px; grid-template-columns: repeat(auto-fill, minmax(240px, 1fr)); align-items:start; }
        @media (max-width: 1000px) { .df-four { grid-template-columns: repeat(2, minmax(0, 1fr)); } }
        @media (max-width: 560px) { .df-four { grid-template-columns: 1fr; } }
        .df-also { font-weight:800; margin:18px 0 6px; opacity:0.8; }
        .df-box { border:1px solid var(--border-color); border-top:5px solid #94a3b8; border-radius:var(--radius-md); background:var(--bg-secondary); padding:10px 12px; }
        .df-box.role { border-top-color:#22c55e; }
        .df-box.small { font-size:0.9em; opacity:0.9; }
        .df-word { font-weight:900; font-size:1.15rem; letter-spacing:0.04em; }
        .df-q { font-style:italic; font-size:0.85rem; opacity:0.85; margin:2px 0 2px; }
        .df-job { margin-top:10px; }
        .df-job-h { font-weight:800; font-size:0.78rem; text-transform:uppercase; letter-spacing:0.05em; opacity:0.7; }
        .df-act { margin:3px 0 0 2px; font-size:0.9rem; }
        .df-act summary { cursor:pointer; list-style:none; }
        .df-act summary::before { content:'▸ '; opacity:0.5; }
        .df-act[open] summary::before { content:'▾ '; }
        .df-act .v { font-style:italic; opacity:0.85; margin:2px 0 0 14px; font-size:0.85rem; }
        .df-act .c { font-size:0.76rem; margin:2px 0 4px 14px; }
        .df-pieces { display:grid; gap:10px; grid-template-columns: repeat(auto-fill, minmax(340px, 1fr)); align-items:start; margin-top:8px; }
        .df-piece .r { font-size:0.8rem; margin-top:2px; }
        .df-vs { font-size:0.68rem; font-weight:700; border:1px solid var(--border-color); border-radius:8px; padding:0 5px; opacity:0.8; }
        .df-badge { font-size:0.66rem; font-weight:800; border-radius:8px; padding:0 6px; margin-left:4px; }
        .df-badge.on { background:#22c55e; color:#06240f; } .df-badge.off { background:#64748b; color:#fff; } .df-badge.none { background:#ef4444; color:#fff; }
        .df-v-error { border-top-color:#ef4444; } .df-v-model { border-top-color:#f59e0b; } .df-v-sound { border-top-color:#22c55e; }
        .df-exotic { font-size:0.66rem; font-weight:800; background:#f59e0b; color:#111; border-radius:8px; padding:0 6px; margin-left:6px; vertical-align:middle; }
        .sm-grid { display:grid; gap:10px; grid-template-columns: repeat(auto-fill, minmax(290px, 1fr)); align-items:start; }
        .sm-box { border:1px solid var(--border-color); border-top-width:4px; border-radius:var(--radius-md); background:var(--bg-secondary); padding:8px 10px; }
        .sm-box[data-st="engine"] { border-top-color:#22c55e; }
        .sm-box[data-st="design"] { border-top-color:#94a3b8; }
        .sm-box .sm-h { font-weight:800; font-size:0.92rem; }
        .sm-title { all:unset; cursor:pointer; display:block; font-weight:800; font-size:0.92rem; margin-bottom:6px; }
        .sm-title:hover { text-decoration:underline; }
        .sm-box.has-kids { grid-column: 1 / -1; }
        .sm-nest { margin:8px 0 2px 10px; padding-left:10px; border-left:2px dashed var(--border-color); }
        .sm-in { font-size:0.74rem; font-weight:700; opacity:0.75; margin:2px 0 6px; }
        .sm-up { font-size:0.7rem; opacity:0.65; margin-bottom:3px; }
        .sm-rootbox { margin:6px 0 4px; max-width:900px; border-top-width:4px; }
        .sm-rootbox .sm-cells { grid-template-columns:repeat(auto-fill, minmax(180px, 1fr)); }
        .sm-root { display:flex; flex-wrap:wrap; align-items:center; gap:6px; margin:0 0 8px; font-size:0.85rem; }
        .sm-root .sm-title { display:inline; margin:0; }
        .sm-root .sm-cell { display:inline-block; }
        .sm-rootbox .sm-cell.on { background:var(--primary-color); color:#fff; border-color:transparent; }
        .sm-rootbox .sm-cell.off { opacity:0.45; }
        .sm-has { opacity:0.6; font-size:0.7rem; }
        .sm-cells { display:grid; grid-template-columns:repeat(auto-fill, minmax(120px, 1fr)); gap:4px; }
        .sm-cell { cursor:pointer; text-align:left; font:600 0.78rem/1.25 inherit; padding:5px 7px; border-radius:6px; min-height:0; min-width:0;
                   border:1px solid var(--border-color); background:rgba(255,255,255,0.04); color:var(--text-primary); }
        .sm-cell[data-st="engine"] { border-left:3px solid #22c55e; }
        .sm-cell[data-st="design"] { border-left:3px solid #94a3b8; opacity:0.8; }
        .sm-cell:hover { background:rgba(255,255,255,0.1); }
        .cls-grid { display:grid; gap:10px; grid-template-columns:1fr; }
        .cls-box { border:1px solid var(--border-color); border-left-width:4px; border-radius:var(--radius-md); background:var(--bg-secondary); padding:8px 10px; }
        .cls-box[data-kind="plan"] { border-left-color:#38bdf8; } .cls-box[data-kind="player"] { border-left-color:#f59e0b; }
        .cls-h { font-weight:800; font-size:0.95rem; } .cls-ext { font-weight:600; font-size:0.75rem; opacity:0.7; }
        .cls-t { font-size:0.68rem; text-transform:uppercase; letter-spacing:0.06em; opacity:0.65; margin:8px 0 2px; font-weight:800; }
        .cls-tbl { width:100%; border-collapse:collapse; font-size:0.8rem; } .cls-tbl td { padding:2px 6px 2px 0; vertical-align:top; border-bottom:1px solid var(--border-color); }
        .cls-tbl tr.inh { opacity:0.55; } .cls-tbl tr.own td:first-child { box-shadow: inset 3px 0 0 #22c55e; padding-left:6px; }
        .cls-pos { display:inline-block; min-width:2.6em; font-weight:700; font-size:0.72rem; } .cls-pos.all { opacity:0.6; font-weight:500; }
        .cls-from { font-size:0.7rem; opacity:0.75; white-space:nowrap; } .cls-note { opacity:0.65; font-size:0.72rem; }
        .cls-used { font-size:0.74rem; opacity:0.8; margin-top:6px; }
        .cls-box[data-kind="role"] { border-left-color:#a78bfa; }
        .cls-roles { display:flex; flex-wrap:wrap; gap:4px; } .cls-role { font-size:0.74rem; border:1px solid var(--border-color); border-radius:999px; padding:1px 8px; }
        .cls-role.cur { background:var(--primary-color); color:#fff; border-color:transparent; }
        .cls-role.curated { font-weight:800; } .cls-role.derived { font-style:italic; opacity:0.75; }
        .cls-more summary { cursor:pointer; font-size:0.74rem; opacity:0.7; } .cls-more { flex-basis:100%; }
        .cls-links { display:flex; flex-wrap:wrap; gap:4px 10px; align-items:center; margin-top:6px; font-size:0.76rem; }
        .cls-tag { all:unset; cursor:pointer; font-weight:800; font-size:0.72rem; padding:0 7px; border-radius:6px; background:rgba(167,139,250,0.25); }
        .cls-link a { color:#fbbf24; text-decoration:none; }
        .cls-sheet th { text-align:left; font-size:0.66rem; text-transform:uppercase; letter-spacing:0.05em; opacity:0.6; padding:2px 6px 2px 0; }
        .cls-sheet a { color:#fbbf24; text-decoration:none; }
        .cls-tbl td.inh, .cls-tbl tr.inh { opacity:0.55; } .cls-tbl td.brd { opacity:0.7; } .cls-tbl td.own { font-weight:700; }
        .cls-l { display:grid; grid-template-columns: 8.5em minmax(12em, max-content) max-content 1fr; gap:0 10px; font-family: ui-monospace, Menlo, Consolas, monospace; font-size:0.76rem; padding:1px 0; align-items:baseline; }
        .cls-l.inh { opacity:0.55; } .cls-l-type { color:#93c5fd; } .cls-l-name { font-weight:700; } .cls-l-pos { color:#fbbf24; font-weight:600; }
        .cls-l-par { font-weight:400; opacity:0.8; } .cls-l-val .tx-link, .cls-l-name .tx-link { font-family: system-ui, sans-serif; }
        .cls-l-note { opacity:0.6; font-size:0.72rem; } .cls-l-val a { color:#fbbf24; text-decoration:none; }
        .cls-inh { margin-top:6px; } .cls-inh summary { cursor:pointer; font-size:0.74rem; opacity:0.7; }
        .cls-code { margin:8px 0 2px; padding:8px 10px; background:rgba(0,0,0,0.35); border-radius:8px; font-size:0.75rem; line-height:1.45; overflow:auto; white-space:pre; }
        .cls-kids { margin:10px 0 2px 12px; padding-left:10px; border-left:2px dashed var(--border-color); display:grid; gap:8px; }
        .cls-slots { display:grid; grid-template-columns:repeat(auto-fill, minmax(260px, 1fr)); gap:8px; margin-top:4px; } .cls-slots .cls-box { margin:0; } .cls-slot-use > summary { font-size:0.78rem; opacity:0.7; cursor:pointer; }
        .sm-meta { display:block; font-weight:500; font-size:0.66rem; opacity:0.6; margin-top:2px; }
        .sm-pop { position:fixed; inset:0; background:rgba(0,0,0,0.55); z-index:1000; display:flex; align-items:center; justify-content:center; padding:16px; }
        .sm-pop[hidden] { display:none; }
        .sm-pop-box { position:relative; background:var(--bg-secondary); border:1px solid var(--border-color); border-radius:12px; padding:14px 16px;
                      max-width:560px; width:100%; max-height:80vh; overflow:auto; font-size:0.86rem; }
        .sm-pop-box h3 { margin:0 26px 4px 0; font-size:1rem; }
        .sm-pop-box ul { margin:4px 0 8px 18px; padding:0; }
        .sm-pop-x { all:unset; position:absolute; top:6px; right:8px; cursor:pointer; font-size:1.3rem; line-height:1; padding:2px 8px; }
        .sm-box .sm-sub { font-size:0.74rem; opacity:0.75; margin-top:2px; }
        .sm-tbl { width:100%; border-collapse:collapse; margin-top:6px; font-size:0.82rem; }
        .sm-tbl th { text-align:left; font-size:0.68rem; text-transform:uppercase; letter-spacing:0.05em; opacity:0.65; padding:2px 4px; border-bottom:1px solid var(--border-color); }
        .sm-tbl td { padding:3px 4px; border-bottom:1px solid var(--border-color); vertical-align:top; }
        .sm-tbl tr:last-child td { border-bottom:none; }
        .sm-tbl td.sm-more { font-size:0.74rem; opacity:0.85; }
        .sm-tbl .tx-link { text-align:left; }
        .sm-tbl a[data-sm-jump] { color:#fbbf24; text-decoration:none; }
        .sm-cards { display:flex; flex-wrap:wrap; align-items:center; gap:3px 4px; margin:3px 0 2px 10px; font-size:0.7rem; }
        .sm-cards-k { opacity:0.6; font-style:italic; margin-right:2px; }
        .sm-state { font-weight:700; }
        .sm-n { display:inline-block; min-width:1.4em; height:1.4em; line-height:1.4em; text-align:center; border-radius:50%;
                background:var(--primary-color); color:#fff; font-size:0.7rem; margin-right:6px; }
        .sm-cards .tx-link { border:1px solid var(--border-color); border-radius:999px; padding:0 6px; opacity:0.85; }
        .tx-pills { display:flex; flex-wrap:wrap; gap:8px; margin: 0 0 12px; }   /* = #finances .fn-pills (11/30 owner: consistency) */
        .tx-pills.sub { margin-top:-4px; padding-left:12px; border-left:3px solid var(--border-color, #374151); }
        .tx-pill { padding:8px 14px; border-radius:999px; cursor:pointer; font-weight:700; font-size:0.9rem; min-width:0;
                   border:1px solid var(--border-color); background:transparent; color:var(--text-primary); }
        .tx-pill.on { background:var(--primary-color); color:#fff; border-color:var(--primary-color); }
        .tx-pill .n { opacity:0.7; font-weight:600; margin-left:5px; }   /* 11/30 owner: every pill shows how many things are in it */
        .tx-search { width:100%; max-width:340px; padding:6px 10px; border-radius:8px; border:1px solid var(--border-color);
                     background:var(--bg-secondary); color:var(--text-primary); font-size:0.85rem; }
        .tx-moment { margin: 18px 0 4px; font-size:1.05rem; font-weight:800; }
        .tx-principle { margin: 12px 0 4px; font-size:0.78rem; font-weight:800; letter-spacing:0.06em; text-transform:uppercase; opacity:0.75; }
        .tx-grid { display:grid; gap:6px; grid-template-columns: repeat(auto-fill, minmax(300px, 1fr)); }
        .tx-card { border:1px solid var(--border-color); border-left-width:4px; border-radius:var(--radius-md); background:var(--bg-secondary); padding:8px 10px; }
        .tx-card[data-reach="played"] { border-left-color:#22c55e; }
        .tx-card[data-reach="placed"] { border-left-color:#0ea5e9; }
        .tx-card[data-reach="job"]    { border-left-color:#f59e0b; }
        .tx-card[data-reach="named"]  { border-left-color:var(--border-color); }
        /* The legend: the same colours as dots on the reach pills. */
        .tx-dot { display:inline-block; width:10px; height:10px; border-radius:50%; margin-right:6px; vertical-align:baseline; border:1px solid var(--border-color); }
        .tx-dot[data-reach="played"] { background:#22c55e; border-color:#22c55e; }
        .tx-dot[data-reach="placed"] { background:#0ea5e9; border-color:#0ea5e9; }
        .tx-dot[data-reach="job"]    { background:#f59e0b; border-color:#f59e0b; }
        .tx-legend { font-size:0.78rem; opacity:0.75; margin: 10px 0 -2px; }
        .tx-title { font-weight:700; font-size:0.9rem; }
        .tx-meta { font-size:0.72rem; opacity:0.75; margin-top:2px; }
        .tx-cue { font-size:0.8rem; margin-top:4px; opacity:0.9; }
        .tx-line { font-size:0.74rem; margin-top:4px; }
        .tx-h { margin: 18px 0 6px; font-size:0.95rem; font-weight:800; }
        .tx-list { margin:0; padding-left: 18px; font-size:0.85rem; line-height:1.55; }
        .tx-list ul { padding-left: 18px; }
        .tx-dim { opacity:0.7; }
        .tx-card { cursor:pointer; }
        .tx-map { display:grid; gap:5px; max-width:980px; }
        .tx-maprow { padding:7px 10px; }
        .tx-grid-compact { grid-template-columns: repeat(auto-fill, minmax(230px, 1fr)); gap:4px; }
        .tx-pcard { padding:5px 9px; font-size:0.86rem; line-height:1.3; }
        .tx-pcard .tx-title { font-weight:600; }
        .tx-sheet.full { left:0; width:100vw; border-left:none; }
        .tx-sheet.full > .tx-sheet-in { max-width:960px; margin:0 auto; }
        .tx-link { color:#38bdf8; cursor:pointer; text-decoration:underline; text-underline-offset:2px; background:none; border:0; padding:0; font:inherit; min-height:0; min-width:0; }
        .tx-code { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size:0.78rem; }
        .tx-row { border:1px solid var(--border-color); border-left-width:4px; border-radius:var(--radius-md); background:var(--bg-secondary); padding:7px 10px; margin:5px 0; cursor:pointer; }
        .tx-row[data-status="concept"] { border-left-color:#22c55e; }
        .tx-row[data-status="unnamed"] { border-left-color:#f43f5e; }
        .tx-row[data-status="fudge"]   { border-left-color:#a855f7; }
        .tx-dot[data-reach="unnamed"] { background:#f43f5e; border-color:#f43f5e; }
        .tx-dot[data-reach="fudge"]   { background:#a855f7; border-color:#a855f7; }
        .tx-dot[data-reach="concept"] { background:#22c55e; border-color:#22c55e; }
        .tx-sheet-back { position:fixed; inset:0; background:rgba(0,0,0,0.55); z-index:900; }
        .tx-sheet { position:fixed; top:0; right:0; bottom:0; width:min(760px, 100vw); z-index:901; overflow:auto;
                    background:var(--bg-primary, #0f172a); border-left:1px solid var(--border-color); padding:14px 16px 40px; }
        .tx-sheet h3 { margin:0 0 2px; font-size:1.1rem; }
        .tx-sheet h4 { margin:16px 0 4px; font-size:0.74rem; letter-spacing:0.07em; text-transform:uppercase; opacity:0.75; }
        .tx-kv { display:grid; grid-template-columns: 130px 1fr; gap:3px 10px; font-size:0.84rem; }
        .tx-kv dt { opacity:0.7; } .tx-kv dd { margin:0; }
        .tx-src { margin:6px 0 0; padding:10px; border-radius:8px; background:#0b1220; color:#e2e8f0; overflow:auto; max-height:60vh;
                  font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size:0.74rem; line-height:1.45; white-space:pre; }
        .tx-src .ln { display:inline-block; width:3.2em; margin-right:10px; text-align:right; opacity:0.45; user-select:none; }
        .tx-src .hit { background:rgba(250,204,21,0.18); display:inline-block; min-width:100%; }
        .tx-crumb { font-size:0.9rem; margin:6px 0; }
        .tx-tbl { border-collapse:collapse; font-size:0.78rem; width:100%; margin:4px 0 2px; }
        .tx-tbl th { text-align:left; opacity:0.65; font-weight:600; padding:2px 8px 2px 0; white-space:nowrap; }
        .tx-tbl td { padding:3px 8px 3px 0; border-top:1px solid var(--border-color); vertical-align:top; overflow-wrap:anywhere; }
        .tx-tbl td.tx-code { white-space:nowrap; overflow-wrap:normal; }
        .tx-tname { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-weight:700; font-size:0.86rem; margin-top:10px; }
        .tx-scroll { overflow-x:auto; }
        .tx-where { display:flex; gap:5px; margin-top:6px; }
        .tx-chip { padding:2px 8px; border-radius:6px; font-size:0.7rem; font-weight:700; line-height:1.5; min-height:0; min-width:0;
                   border:1px solid var(--border-color); background:transparent; color:var(--text-primary); }
        .tx-chip.on { cursor:pointer; border-color:#38bdf8; background:rgba(56,189,248,0.12); }
        .tx-chip.off { opacity:0.3; filter:grayscale(1); }
        .tx-chip.half { cursor:pointer; border:1px dashed #f59e0b; background:rgba(245,158,11,0.10); opacity:0.85; }
        .tx-card[data-reach="engine"] { border-left-color:#f43f5e; }
        .tx-card[data-reach="fudge"]  { border-left-color:#a855f7; }
        .tx-dot[data-reach="engine"] { background:#f43f5e; border-color:#f43f5e; }
        .tx-sync { margin:10px 0 2px; padding:8px 10px; border:1px solid var(--border-color); border-radius:var(--radius-md); font-size:0.8rem; display:flex; flex-wrap:wrap; gap:6px 12px; align-items:center; }
        .tx-sync.bad { border-color:#f43f5e; background:rgba(244,63,94,0.08); }
        .tx-sync .d { flex-basis:100%; }
      </style>
      <div class="screen-content" style="max-width:1400px; margin:0 auto;"><div class="tx-wrap" id="tx-body"></div></div>   <!-- the same container as #finances (11/30 owner: consistency) -->
      <div id="tx-detail"></div>`;
    this.element = div;
    div.addEventListener('change', async (e) => {   // the team sheet: which variant of his position a man plays (mig 5088)
      const sel = e.target.closest('select.cls-sheet'); if (!sel) return;
      try {
        const res = await this.auth.fetch('/api/game/slot-variant', { method: 'PUT', headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ team: sel.dataset.team, shirt: Number(sel.dataset.shirt), slot_class_id: sel.value ? Number(sel.value) : null }) });
        if (!res.ok) throw new Error('HTTP ' + res.status);
        await this._load(); this._render();
      } catch (_) { sel.disabled = true; }
    });
    div.addEventListener('click', (e) => {
      const open = e.target.closest('[data-tx-open]');
      if (open) { e.stopPropagation(); this._open(open.dataset.txOpen, open.dataset.k, open.dataset.sec); return; }
      const cj = e.target.closest('[data-cls-jump]');
      if (cj) { e.preventDefault(); this.clsTag = ''; this._render(); const el = this.find('#cls-' + cj.dataset.clsJump); if (el) { el.scrollIntoView({ behavior: 'smooth', block: 'center' }); el.animate([{ outline: '3px solid #f59e0b' }, { outline: '3px solid transparent' }], 1600); } return; }
      const secj = e.target.closest('[data-sm-sec]');
      if (secj) { e.preventDefault(); const el = this.find('#sm-sec-' + secj.dataset.smSec); if (el) el.scrollIntoView({ behavior: 'smooth', block: 'start' }); return; }
      const pop = e.target.closest('[data-sm-pop]');
      if (pop) {
        e.preventDefault();
        const box = this.find('.sm-pop');
        if (!box) return;
        if (pop.dataset.smPop === 'x' || !this._smPopHtml) { box.hidden = true; return; }
        box.querySelector('.sm-pop-body').innerHTML = this._smPopHtml(pop.dataset.smPop);
        box.hidden = false;
        return;
      }
      if (e.target.classList && e.target.classList.contains('sm-pop')) { e.target.hidden = true; return; }
      const jump = e.target.closest('[data-sm-jump]');
      if (jump) { e.preventDefault(); let box = this.find('#sm-' + jump.dataset.smJump); if (!box) { this.smMoment = ''; this.smStatus = 'all'; this._render(); box = this.find('#sm-' + jump.dataset.smJump); } if (box) { box.scrollIntoView({ behavior: 'smooth', block: 'center' }); box.animate([{ outline: '3px solid #f59e0b' }, { outline: '3px solid transparent' }], 1600); } return; }
      const b = e.target.closest('[data-tx]');
      if (!b) return;
      const [k, v] = [b.dataset.tx, b.dataset.v];
      if (k === 'sync') { this._syncNow(); return; }
      if (k === 'close') { this.detail = null; this.trail = []; this._renderDetail(); return; }
      if (k === 'watch') { this._watch(Number(v)); return; }
      if (k === 'back') { this.detail = this.trail.pop() || null; this._renderDetail(); return; }
      if (k === 'verdict') { this._verdict(b.dataset.code, v); return; }
      if (k === 'tab') this.tab = v;
      else if (k === 'plevel') this.plevel = v;
      else if (k === 'moment') this.moment = v;
      else if (k === 'reach') this.reach = v;
      else if (k === 'kind') this.kind = v;
      else if (k === 'clstag') this.clsTag = v;
      else if (k === 'clsvs') this.clsVs = v;
      else if (k === 'smm') this.smMoment = v;
      else if (k === 'sms') this.smStatus = v;
      else if (k === 'defshow') this.defShow = v;
      else if (k === 'defview') this.defView = v;
      else if (k === 'srcview') this.srcView = v;
      else if (k === 'pmoment') this.pmoment = v;
      else if (k === 'defmodel') this.defModel = Number(v);
      else if (k === 'club') { this.club = Number(v) === this.club ? null : Number(v); }
      else if (k === 'plclub') { this.plClub = v === '' ? null : Number(v); this.player = null; }
      else if (k === 'player') { const [tm, sh] = v.split(':').map(Number); this.tab = 'players'; this.plClub = tm;
                                 this.player = this.player && this.player.team === tm && this.player.shirt === sh ? null : { team: tm, shirt: sh };
                                 if (this.player) this._loadPlayer(tm, sh); }
      else if (k === 'openmodel') { this.tab = 'concepts'; this.moment = 'out_of_possession'; this.defView = 'models'; this.defModel = Number(v); }
      else if (k === 'engine') this.engine = v;
      this._render();
    });
    div.addEventListener('input', (e) => {
      if (!e.target.matches('[data-tx-search]')) return;
      this.search = e.target.value;
      this._renderConceptList();
    });
    return div;
  }

  onEnter() {
    this._render();
    const copy = window.MessageCopy ? MessageCopy.load(this.auth).catch(() => {}) : Promise.resolve();
    // Every visit reads it again, and every read checks the engine's C++ against the database
    // first (backend TaxonomySync) — the sync line says when.
    Promise.all([copy, this._load()]).then(() => this._render());
  }

  async _load() {
    this.error = false;
    try {
      const res = await this.auth.fetch('/api/tactic-plans/taxonomy');
      if (!res.ok) throw new Error('HTTP ' + res.status);
      this.data = await res.json();
    } catch (_) { this.error = true; }
  }

  // ── lookups over the one payload ───────────────────────────────────────
  _index() {
    if (this._ix && this._ix.d === this.data) return this._ix;
    const d = this.data, ix = { d, concept: new Map(), byName: new Map(), cls: new Map(), kids: new Map(), behOf: new Map(), behIn: new Map(), beh: new Map() };
    for (const c of d.concepts || []) { ix.concept.set(c.id, c); ix.byName.set(c.name, c); }
    for (const k of d.classes || []) {
      if (!ix.cls.has(k.name)) ix.cls.set(k.name, k);
      if (k.parent) { if (!ix.kids.has(k.parent)) ix.kids.set(k.parent, []); ix.kids.get(k.parent).push(k.name); }
    }
    for (const b of d.behaviours || []) {
      ix.beh.set(b.code, b);
      if (b.concept_id != null) { if (!ix.behOf.has(b.concept_id)) ix.behOf.set(b.concept_id, []); ix.behOf.get(b.concept_id).push(b); }
      if (b.class) { if (!ix.behIn.has(b.class)) ix.behIn.set(b.class, []); ix.behIn.get(b.class).push(b); }
    }
    this._ix = ix;
    return ix;
  }
  // The placement class behind a board rule: cover_shadow → CoverShadowRule (shared/tactics/TacticGeometry.hpp).
  _ruleClass(rule) { return String(rule || '').split('_').map(w => w.charAt(0).toUpperCase() + w.slice(1)).join('') + 'Rule'; }

  // sec = the sheet section to land on ('behaviours' | 'classes').
  _open(type, key, sec) {
    if (this.detail) this.trail.push({ type: this.detail.type, key: this.detail.key });
    this.detail = { type, key, sec };
    this._renderDetail();
  }

  // Where a concept lives → { game: [behaviours that play it], classes: [C++ class names] }.
  // The classes are its behaviours' own and the placement class of its board jobs.
  _where(c) {
    const ix = this._index(), game = ix.behOf.get(c.id) || [], classes = [];
    const add = (n) => { if (n && ix.cls.has(n) && !classes.includes(n)) classes.push(n); };
    for (const b of game) add(b.class);
    for (const j of this.data.jobs || []) if (j.concept_id === c.id && j.rule && j.rule !== 'home') add(this._ruleClass(j.rule));
    // played = the sim itself runs it; built = there is engine code no side uses yet.
    const inSim = game.some(b => b.in_sim !== false) || !!c.act;
    return { game, classes, played: inSim, built: !inSim && game.length > 0 };
  }

  // The three chips: 🗄 DB · 🎮 Game · ⚙️ C++ — lit ones go to their own place.
  _whereHtml(c, esc) {
    const w = this._where(c);
    const chip = (tier, on, attrs) => on
      ? `<button type="button" class="tx-chip on" title="${esc(this._t(tier + '_tip'))}" ${attrs}>${esc(this._t(tier))}</button>`
      : `<span class="tx-chip off" title="${esc(this._t(tier + '_no'))}">${esc(this._t(tier))}</span>`;
    const game = `data-tx-open="game" data-k="${c.id}"`;
    // code with no class of its own (a free function) → the behaviour, which shows its source
    const code = w.classes.length === 1 ? `data-tx-open="class" data-k="${esc(w.classes[0])}"`
      : w.classes.length ? `data-tx-open="concept" data-k="${c.id}" data-sec="classes"`
      : w.game.length === 1 ? `data-tx-open="behaviour" data-k="${esc(w.game[0].code)}"` : `data-tx-open="concept" data-k="${c.id}" data-sec="behaviours"`;
    const gameChip = w.built
      ? `<button type="button" class="tx-chip half" title="${esc(this._t('where_game_built'))}" ${game}>${esc(this._t('where_game'))}</button>`
      : chip('where_game', w.played, game);
    return `<div class="tx-where">${chip('where_db', true, `data-tx-open="db" data-k="${c.id}"`)}${gameChip}${chip('where_code', w.classes.length > 0 || w.game.length > 0, code)}</div>`;
  }

  // How far a concept reaches.
  _reach(c) {
    if (c.act || (this._index().behOf.get(c.id) || []).length) return 'played';
    if (c.rule && c.rule !== 'home') return 'placed';
    if (c.job) return 'job';
    return 'named';
  }

  _render() {
    const el = this.find('#tx-body');
    if (el) el.classList.toggle('wide', ['machines', 'defending', 'clubs', 'managers', 'players'].includes(this.tab));
    if (!el) return;
    const esc = (v) => this.escapeHtml(String(v == null ? '' : v));
    const head = `<h2 style="margin:0;">${esc(this._t('title'))}</h2>
      <div class="tx-dim" style="font-size:0.85rem; margin-top:4px; max-width:75ch;">${esc(this._t('intro'))}</div>`;
    if (this.error && !this.data) { el.innerHTML = head + `<p>${esc(this._t('failed'))}</p>`; return; }
    if (!this.data) { el.innerHTML = head + `<p class="tx-dim">${esc(this._t('loading'))}</p>`; return; }
    const d = this.data;
    // 11/30 owner: "are they not all equal as things we need to model?" — every pill is an ENTITY TYPE (rows, linked to
    // the others, each to be played by the engine): one flat row, no groups. Defending lives in Concepts (out of possession).
    if (this.tab === 'defending') { this.tab = 'concepts'; this.moment = 'out_of_possession'; if (this.defView === 'concepts') this.defView = 'catalogue'; }
    if (this.tab === 'more') this.tab = 'roles';
    const entities = ['map', 'sources', 'principles', 'concepts', 'styles', 'models', 'formations', 'roles', 'laws', 'techniques', 'ratings', 'learning',
                      'clubs', 'managers', 'players', 'machines', 'classes', 'engine', 'measures'];
    const unsynced = d.sync && d.sync.checked_at && !d.sync.in_sync;
    // how many of each entity there are (owner 11/30: "every pill should show number of things in there")
    const P = d.people || {};
    const count = { map: (d.map || []).length, sources: (d.all_sources || []).length, principles: (d.play_principles || []).length, concepts: (d.concepts || []).length, styles: (d.styles || []).length,
                    models: (d.game_models || []).length, formations: (d.formation_families || []).length, roles: (d.roles || []).length,
                    laws: (d.laws || []).length, techniques: (d.techniques || []).filter(t => t.node === 'technique').length,
                    ratings: (d.attributes || []).length, learning: (() => { let n = 0; while (n < 40 && this._t(`lm_s${n + 1}_h`)) n++; return n || null; })(), clubs: (P.clubs || []).length, managers: (P.spells || []).length,
                    players: (P.players || []).length, machines: (d.machines || []).length, classes: (d.plan_player_classes || []).length,
                    engine: (d.behaviours || []).length, measures: (d.measures || []).length };
    const tabs = `<div class="tx-pills">${entities.map(k => `<button type="button" class="tx-pill ${this.tab === k ? 'on' : ''}" data-tx="tab" data-v="${k}">${esc(this._t('tab_' + k) + (k === 'engine' && unsynced ? ' ⚠' : ''))}${count[k] != null ? `<span class="n">${count[k]}</span>` : ''}</button>`).join('')}</div>`;
    let body = '';
    if (this.tab === 'map') body = this._mapHtml(esc);
    else if (this.tab === 'principles') body = this._principlesHtml(esc);
    else if (this.tab === 'formations') body = this._formationsHtml(esc);
    else if (this.tab === 'styles') body = this._stylesHtml(esc);
    else if (this.tab === 'models') body = this._modelsHtml(esc);
    else if (this.tab === 'concepts') body = this._conceptsHtml(esc);
    else if (this.tab === 'techniques') body = this._techniquesHtml(esc);
    else if (this.tab === 'ratings') body = this._ratingsHtml(esc);
    else if (this.tab === 'sources') body = this._sourcesHtml(esc);
    else if (this.tab === 'laws') body = this._lawsHtml(esc);
    else if (this.tab === 'roles') body = this._rolesHtml(esc);
    else if (this.tab === 'measures') body = this._measuresHtml(esc);
    else if (this.tab === 'learning') body = this._learningHtml(esc);
    else if (this.tab === 'defending') body = this._defendingHtml(esc);
    else if (this.tab === 'clubs') body = this._clubsHtml(esc);
    else if (this.tab === 'managers') body = this._managersHtml(esc);
    else if (this.tab === 'players') body = this._playersHtml(esc);
    else if (this.tab === 'machines') body = this._machinesHtml(esc);
    else if (this.tab === 'classes') body = this._classesHtml(esc);
    else body = this._engineHtml(esc);
    // 11/30 owner: "too much stuff when you click a pill" · "the comments on c++ agreeing should be under the c++ pill" ·
    // "same with db": every page is the pills then its content; the C++ ⇄ database agreement (and the intro) live on
    // ⚙️ Engine → ⚙️ Engine, and the ⚙️ Engine group pill wears ⚠ when they disagree.
    const head2 = this.tab === 'engine' ? `<div class="tx-dim" style="font-size:0.85rem; margin:0 0 8px; max-width:75ch;">${esc(this._t('intro'))}</div>${this._syncHtml(esc)}` : '';
    el.innerHTML = tabs + head2 + body;
    if (this.tab === 'concepts') this._renderConceptList();
    this._renderDetail();
  }

  // ── 🛡 Defending (mig 5117): everything a player can be doing when they have the ball. Owner 11/29: "lay out all
  // basic things a player can be doing … then see how we can categorize them … and what to do with the exotic ones".
  // category (Pressure / Cover / Balance / Recovery = the four states; Keeper; Every moment, Team calls, Their restart =
  // not states) → job → action (title, the player's own words, basic/exotic, the concepts under it).
  // Concepts → Out of possession (11/30: Defending folded into Concepts as a moment): its own pills — the concepts, and the
  // defending catalogue, game models and beliefs (migs 5117–5119).
  _defViewsRow(esc) {
    return `<div class="tx-pills sub">` + [['concepts', 'def_v_concepts'], ['catalogue', 'def_v_catalogue'], ['models', 'def_v_models'], ['beliefs', 'def_v_beliefs']]
      .map(([k, l]) => `<button type="button" class="tx-pill ${this.defView === k ? 'on' : ''}" data-tx="defview" data-v="${k}">${esc(this._t(l))}</button>`).join('') + `</div>`;
  }
  _defendingHtml(esc) {
    // Owner 11/29 "the page is confusing": an outline only — the four states across, job and action NAMES; tap an
    // action for his words and its concepts. Keeper and the non-states sit in a smaller row underneath.
    const views = this._defViewsRow(esc);
    if (this.defView === 'models') return views + this._defModelsHtml(esc);
    if (this.defView === 'beliefs') return views + this._defBeliefsHtml(esc);
    const d = this.data, ix = this._index(), D = d.defending || {};
    const C = D.categories || [], J = D.jobs || [], A = D.actions || [], U = D.unsorted || [];
    const shown = A.filter(a => this.defShow === 'all' || (this.defShow === 'basic' ? a.basic : !a.basic));
    const box = (c, small) => {
      const jobs = J.filter(j => j.category_id === c.id).map(j => [j, shown.filter(a => a.job_id === j.id)]).filter(([, as]) => as.length);
      if (!jobs.length) return '';
      let h = `<div class="df-box ${c.is_role && !small ? 'role' : ''} ${small ? 'small' : ''}"><div class="df-word">${esc(c.word)}</div>
        <div class="df-q">${esc(c.question)}</div>`;
      for (const [j, as] of jobs) {
        h += `<div class="df-job"><div class="df-job-h">${esc(j.title)}</div>`;
        for (const a of as) {
          const links = (a.concepts || []).map(id => ix.concept.get(id)).filter(Boolean).map(cc => this._conceptLink(cc, esc)).join(' · ');
          h += `<details class="df-act"><summary>${esc(a.title)}${a.basic ? '' : `<span class="df-exotic">${esc(this._t('def_exotic'))}</span>`}</summary>
            <div class="v">“${esc(a.voice)}”</div><div class="c">${links || `<span class="tx-dim">${esc(this._t('def_no_concept'))}</span>`}</div></details>`;
        }
        h += `</div>`;
      }
      return h + `</div>`;
    };
    const four = C.filter(c => c.is_role && c.code !== 'keeper'), rest = C.filter(c => !c.is_role || c.code === 'keeper');
    let html = views + `<div class="df-lead">${esc(this._t('def_lead'))}</div>`;
    html += `<div class="tx-pills">` + [['all', 'def_all'], ['basic', 'def_basic'], ['exotic', 'def_exotic']]
      .map(([k, l]) => `<button type="button" class="tx-pill ${this.defShow === k ? 'on' : ''}" data-tx="defshow" data-v="${k}">${esc(this._t(l))}<span class="n">${A.filter(a => k === 'all' || (k === 'basic' ? a.basic : !a.basic)).length}</span></button>`).join('') + `</div>`;
    if (U.length) html += `<div style="color:#ef4444; font-weight:700; margin:6px 0;">${esc(this._t('def_unsorted', { n: U.length, names: U.map(id => (ix.concept.get(id) || {}).title || id).join(', ') }))}</div>`;
    html += `<div class="df-four">${four.map(c => box(c, false)).join('')}</div>`;
    html += `<div class="df-also">${esc(this._t('def_also'))}</div><div class="df-rest">${rest.map(c => box(c, true)).join('')}</div>`;
    return html;
  }

  // 🧩 Game models (mig 5119): a model = its pieces; each piece points at its class (concept) and its library pattern.
  // Grouped by the category its class sits under in the catalogue.
  _defModelsHtml(esc) {
    const d = this.data, ix = this._index(), D = d.defending || {};
    const P = D.pieces || [], M = (D.models || []).filter(m => m.pieces > 0);
    let html = `<div class="df-lead">${esc(this._t('def_models_lead'))}</div>`;
    if (!M.length) return html + `<p class="tx-dim">${esc(this._t('def_models_none'))}</p>`;
    const mid = M.some(m => m.id === this.defModel) ? this.defModel : M[0].id;
    html += `<div class="tx-pills">` + M.map(m => `<button type="button" class="tx-pill ${m.id === mid ? 'on' : ''}" data-tx="defmodel" data-v="${m.id}">${esc(m.name)}<span class="n">${m.pieces}</span></button>`).join('') + `</div>`;
    const mine = P.filter(p => p.model_id === mid);
    const built = (id) => { const c = ix.concept.get(id); return !!c && this._reach(c) === 'played'; };
    const classes = new Set(mine.map(p => p.concept_id).filter(v => v != null));
    const nb = [...classes].filter(built).length;
    html += `<div style="font-weight:700; margin:4px 0 8px;">${esc(this._t('def_models_counts', { pieces: mine.length, classes: classes.size, built: nb,
      nobuilt: classes.size - nb, none: mine.filter(p => p.concept_id == null).length }))}</div>`;
    // category of a class: the first catalogue action that holds it
    const catOf = new Map(), jobCat = new Map((D.jobs || []).map(j => [j.id, j.category_id]));
    for (const a of D.actions || []) for (const c of a.concepts || []) if (!catOf.has(c)) catOf.set(c, jobCat.get(a.job_id));
    const cats = (D.categories || []).concat([{ id: -1, word: this._t('def_piece_other'), is_role: false }]);
    html += `<div class="df-pieces">`;
    for (const c of cats) {
      const ps = mine.filter(p => (catOf.get(p.concept_id) ?? -1) === c.id);
      if (!ps.length) continue;
      html += `<div class="df-box ${c.is_role ? 'role' : ''}"><div class="df-word">${esc(c.word)} <span class="tx-dim" style="font-size:0.8rem;">${ps.length}</span></div>`;
      for (const p of ps) {
        const cc = p.concept_id != null && ix.concept.get(p.concept_id);
        const cls = cc ? `${this._conceptLink(cc, esc)} <span class="df-badge ${built(cc.id) ? 'on' : 'off'}">${esc(this._t(built(cc.id) ? 'def_piece_built' : 'def_piece_notbuilt'))}</span>`
                       : `<span class="df-badge none">${esc(this._t('def_piece_noclass'))}</span>`;
        const roles = (p.roles || []).map(r => `<div class="r"><b>${esc(r.role)}</b> — ${esc(r.job)}</div>`).join('');
        html += `<details class="df-act df-piece"><summary>${esc(p.title)}${p.vs ? ` <span class="df-vs">${esc(this._t('def_piece_vs', { f: p.vs }))}</span>` : ''}</summary>
          <div class="v"><b>${esc(this._t('def_piece_when'))}:</b> ${esc(p.trigger || p.situation || '')}</div>
          ${p.situation && p.trigger ? `<div class="v tx-dim">${esc(p.situation)}</div>` : ''}
          <div class="v"><b>${esc(this._t('def_piece_so'))}:</b> ${esc(p.action || '')}</div>${roles ? `<div class="v">${roles}</div>` : ''}
          ${p.stats ? `<div class="v tx-dim">${esc(this._t('def_piece_stats', { n: p.stats.count, rate: p.stats.rate, league: p.stats.league, won: p.stats.won, source: p.stats.source }))}</div>` : ''}
          ${(() => { const u = (((this.data.people || {}).usage) || []).find(x => x.piece_id === p.id); if (!u) return '';
            return `<div class="v" style="color:${u.fired ? '#22c55e' : '#f59e0b'};">${esc(u.matches ? this._t('def_piece_engine', { p: (u.p / 10).toFixed(1), fired: u.fired, chances: u.chances, won: u.fired ? Math.round(100 * u.won / u.fired) : 0, m: u.matches })
                                                                                     : this._t('def_piece_engine_none', { p: (u.p / 10).toFixed(1) }))}</div>`; })()}
          <div class="c">${cls}</div></details>`;
      }
      html += `</div>`;
    }
    return html + `</div>`;
  }

  // 💭 Beliefs (mig 5119): what a player thinks defending IS; verdict; the classes it makes him overuse / neglect.
  _defBeliefsHtml(esc) {
    const d = this.data, ix = this._index(), B = (d.defending || {}).beliefs || [];
    let html = `<div class="df-lead">${esc(this._t('def_beliefs_lead'))}</div><div class="df-pieces">`;
    for (const v of ['error', 'model', 'sound']) {
      const bs = B.filter(b => b.verdict === v);
      if (!bs.length) continue;
      html += `<div class="df-box df-v-${v}"><div class="df-word">${esc(this._t('def_verdict_' + v))} <span class="tx-dim" style="font-size:0.8rem;">${bs.length}</span></div>`;
      for (const b of bs) {
        const chips = (eff) => (b.concepts || []).filter(x => x.effect === eff).map(x => ix.concept.get(x.id)).filter(Boolean).map(c => this._conceptLink(c, esc)).join(' · ');
        const line = (eff) => { const h = chips(eff); return h ? `<div class="c"><b>${esc(this._t('def_belief_' + eff))}:</b> ${h}</div>` : ''; };
        html += `<details class="df-act"><summary>“${esc(b.belief)}”</summary>
          <div class="v"><b>${esc(this._t('def_belief_does'))}:</b> ${esc(b.does)}</div>
          ${b.ignores && b.ignores !== '—' ? `<div class="v"><b>${esc(this._t('def_belief_ignores'))}:</b> ${esc(b.ignores)}</div>` : ''}
          ${line('overuses')}${line('neglects')}${line('uses')}</details>`;
      }
      html += `</div>`;
    }
    return html + `</div>`;
  }

  // ── 🏟 Clubs · 🧑‍💼 Managers · 🏃 Players (owner 11/29: "club, manager, player pages with all we have on them db, c++
  // machines classes etc" · "this should get updated with engine and vice versa"). One data source (the taxonomy fetch's
  // `people` + the rest of it); the engine reads the same rows and writes back what it did (game_piece_engine_usage).
  _people() { return (this.data && this.data.people) || {}; }
  _spellLine(sp, esc) {
    return esc(this._t('pp_spell_line', { m: sp.matches, press: sp.pressures, third: sp.their_third, share: sp.share,
      ppda: sp.ppda, poss: sp.possession, cp: sp.counterpress }));
  }
  _clubsHtml(esc) {
    const P = this._people(), C = P.clubs || [], S = P.spells || [], PL = P.players || [];
    const cls = new Map((this.data.plan_player_classes || []).map(c => [c.id, c]));
    const models = new Map((((this.data.defending || {}).models) || []).map(m => [m.id, m]));
    let html = `<div class="df-lead">${esc(this._t('pp_clubs_lead'))}</div><div class="df-pieces">`;
    for (const c of C) {
      const sp = S.filter(x => x.team_id === c.id), open = this.club === c.id, plan = c.plan_class_id && cls.get(c.plan_class_id);
      const mm = c.manager_model_id && models.get(c.manager_model_id);
      html += `<div class="df-box ${open ? 'role' : ''}"><button type="button" class="sm-title" data-tx="club" data-v="${c.id}">${esc(c.name)}</button>
        <div class="tx-dim" style="font-size:0.8rem;">${esc(this._t('pp_club_meta', { f: c.formation || '—', plan: plan ? plan.title : this._t('pp_generic_plan'), n: PL.filter(p => p.team_id === c.id).length }))}</div>`;
      if (mm) html += `<div style="font-size:0.82rem; margin-top:4px;">${esc(this._t('pp_plays_model'))} <button type="button" class="tx-link" data-tx="openmodel" data-v="${mm.id}">${esc(mm.name)}</button></div>`;
      for (const x of sp) html += `<div style="font-size:0.8rem; margin-top:4px;"><b>${esc(x.manager)}</b> ${esc(x.first)} → ${esc(x.last)} · ${this._spellLine(x, esc)}${x.pieces ? ` · <button type="button" class="tx-link" data-tx="openmodel" data-v="${x.model_id}">${esc(this._t('pp_pieces', { n: x.pieces }))}</button>` : ''}</div>`;
      if (open) {
        html += `<div class="df-job"><div class="df-job-h">${esc(this._t('pp_squad'))}</div>`;
        for (const p of PL.filter(p => p.team_id === c.id))
          html += `<div class="df-act"><button type="button" class="tx-link" data-tx="player" data-v="${c.id}:${p.shirt}">${esc(p.shirt + ' · ' + p.name)}</button> <span class="tx-dim">${esc(p.position || '')}</span></div>`;
        html += `</div>`;
      }
      html += `</div>`;
    }
    return html + `</div>`;
  }
  _managersHtml(esc) {
    const P = this._people(), S = P.spells || [], C = new Map((P.clubs || []).map(c => [c.id, c]));
    let html = `<div class="df-lead">${esc(this._t('pp_managers_lead'))}</div><div class="df-pieces">`;
    for (const x of [...S].sort((a, b) => (a.manager > b.manager ? 1 : -1))) {
      const c = C.get(x.team_id);
      html += `<div class="df-box"><div class="df-word" style="font-size:1rem;">${esc(x.manager)}</div>
        <div class="tx-dim" style="font-size:0.8rem;">${esc((c ? c.name : '') + ' · ' + x.first + ' → ' + x.last)}</div>
        <div style="font-size:0.82rem; margin-top:4px;">${this._spellLine(x, esc)}</div>
        ${x.pieces ? `<button type="button" class="tx-link" data-tx="openmodel" data-v="${x.model_id}">${esc(this._t('pp_pieces', { n: x.pieces }))}</button>` : `<div class="tx-dim" style="font-size:0.78rem;">${esc(this._t('pp_no_pieces'))}</div>`}
        ${c ? ` · <button type="button" class="tx-link" data-tx="club" data-v="${c.id}">${esc(c.name)}</button>` : ''}</div>`;
    }
    return html + `</div>`;
  }
  _playersHtml(esc) {
    const P = this._people(), C = P.clubs || [], PL = P.players || [], ix = this._index();
    const cls = new Map((this.data.plan_player_classes || []).map(c => [c.id, c]));
    const beliefs = new Map((((this.data.defending || {}).beliefs) || []).map(b => [b.id, b]));
    const missing = P.missing || [], pb = P.player_beliefs || [];
    let html = `<div class="df-lead">${esc(this._t('pp_players_lead'))}</div><div class="tx-pills">`
      + `<button type="button" class="tx-pill ${this.plClub == null ? 'on' : ''}" data-tx="plclub" data-v="">${esc(this._t('def_all'))}</button>`
      + C.map(c => `<button type="button" class="tx-pill ${this.plClub === c.id ? 'on' : ''}" data-tx="plclub" data-v="${c.id}">${esc(c.name)}</button>`).join('') + `</div>`;
    const list = PL.filter(p => this.plClub == null || p.team_id === this.plClub);
    if (this.player) html += this._playerSheet(esc, cls, beliefs, missing, pb, ix);
    html += `<div class="df-pieces">`;
    for (const c of C.filter(c => list.some(p => p.team_id === c.id))) {
      html += `<div class="df-box"><div class="df-word" style="font-size:1rem;">${esc(c.name)}</div>`;
      for (const p of list.filter(p => p.team_id === c.id)) {
        const nm = missing.filter(m => m.team_id === c.id && m.shirt === p.shirt).length, nb = pb.filter(b => b.team_id === c.id && b.shirt === p.shirt).length;
        const pc = p.player_class_id && cls.get(p.player_class_id);
        html += `<div class="df-act"><button type="button" class="tx-link" data-tx="player" data-v="${c.id}:${p.shirt}">${esc(p.shirt + ' · ' + p.name)}</button>
          <span class="tx-dim">${esc([p.position, pc ? pc.title : ''].filter(Boolean).join(' · '))}</span>${nm ? ` <span class="df-badge none">${esc(this._t('pp_missing_n', { n: nm }))}</span>` : ''}${nb ? ` <span class="df-badge off">${esc(this._t('pp_beliefs_n', { n: nb }))}</span>` : ''}</div>`;
      }
      html += `</div>`;
    }
    return html + `</div>`;
  }
  _playerSheet(esc, cls, beliefs, missing, pb, ix) {
    const P = this._people(), { team, shirt } = this.player;
    const p = (P.players || []).find(x => x.team_id === team && x.shirt === shirt);
    if (!p) return '';
    const club = (P.clubs || []).find(c => c.id === team) || {};
    const chain = (id) => { const out = []; for (let c = cls.get(id), n = 0; c && n < 8; n++, c = c.parent_id && cls.get(c.parent_id)) out.push(c.title); return out.join(' ← '); };
    const got = this.playerCache.get(team + ':' + shirt);
    const ratings = got ? (got.ratings || []).map(r => `<span class="df-vs">${esc(r.attribute + ' ' + r.rating)}${r.rated ? '' : '*'}</span>`).join(' ') : `<span class="tx-dim">${esc(this._t('loading'))}</span>`;
    const miss = missing.filter(m => m.team_id === team && m.shirt === shirt).map(m => ix.concept.get(m.concept_id)).filter(Boolean).map(c => this._conceptLink(c, esc)).join(' · ');
    const bel = pb.filter(b => b.team_id === team && b.shirt === shirt).map(b => beliefs.get(b.belief_id)).filter(Boolean).map(b => '“' + esc(b.belief) + '”').join(' · ');
    const perc = Object.entries(P.perception || {}).map(([k, v]) => `<span class="df-vs">${esc(k + ' ' + v)}</span>`).join(' ');
    const row = (k, v) => `<div style="display:flex; gap:8px; margin:3px 0;"><b style="flex:0 0 150px;">${esc(this._t(k))}</b><div style="flex:1; min-width:0;">${v}</div></div>`;
    return `<div class="df-box role" style="margin:8px 0;"><div class="df-word">${esc(p.shirt + ' · ' + p.name)}</div>
      <div class="tx-dim">${esc([club.name, p.position, p.age ? this._t('pp_age', { a: p.age }) : ''].filter(Boolean).join(' · '))}</div>
      ${row('pp_class', esc(p.player_class_id ? chain(p.player_class_id) : '—'))}
      ${row('pp_slot_class', esc(p.slot_class_id ? chain(p.slot_class_id) : this._t('pp_best_role')))}
      ${row('pp_ratings', ratings + ` <span class="tx-dim" style="font-size:0.75rem;">${esc(this._t('pp_ratings_note'))}</span>`)}
      ${row('pp_perception', perc + ` <span class="tx-dim" style="font-size:0.75rem;">${esc(this._t('pp_perception_note'))}</span>`)}
      ${row('pp_pieces_h', miss ? esc(this._t('pp_missing')) + ' ' + miss : esc(this._t('pp_holds_all')))}
      ${row('pp_beliefs', bel || esc(this._t('pp_no_beliefs')))}
      ${row('pp_techniques', got ? this._playerTechniquesHtml(esc, got.techniques || []) : `<span class="tx-dim">${esc(this._t('loading'))}</span>`)}
      ${row('pp_brain', got ? this._brainHtml(esc, got.brain, ix, p.name) : `<span class="tx-dim">${esc(this._t('loading'))}</span>`)}
      ${row('pp_machines', esc(this._t('pp_machines_note', { n: (this.data.machines || []).length })) + ` <button type="button" class="tx-link" data-tx="tab" data-v="machines">${esc(this._t('tab_machines'))}</button>`)}
      ${club.manager_model_id ? row('pp_model', `<button type="button" class="tx-link" data-tx="openmodel" data-v="${club.manager_model_id}">${esc((((this.data.defending || {}).models || []).find(m => m.id === club.manager_model_id) || {}).name || '')}</button>`) : ''}
    </div>`;
  }
  // 📊 His real rating per technique (mig 5156, R4: his PL 2015/16 percentile) — best five on show, all in the fold; each links
  // to its technique sheet; ⛔ until the engine plays that rating (R3).
  _playerTechniquesHtml(esc, list) {
    if (!list.length) return `<span class="tx-dim">${esc(this._t('pp_tq_none'))}</span>`;
    const T = new Map((this.data.techniques || []).map(t => [t.id, t]));
    const chip = (r) => { const t = T.get(r.technique_id); return t ? `<button type="button" class="df-vs tx-link" data-tx-open="technique" data-k="${t.id}" title="${esc(this._t('pp_tq_tip', { n: r.n, s: r.success }))}">${esc(t.title + ' ' + r.rating)}</button>` : ''; };
    return `<div>${list.slice(0, 5).map(chip).join(' ')}</div>
      <div class="tx-dim" style="font-size:0.75rem;">${esc(this._t('pp_tq_note'))}</div>
      ${list.length > 5 ? `<details><summary class="tx-dim" style="cursor:pointer;">${esc(this._t('pp_tq_all', { n: list.length }))}</summary><div>${list.map(chip).join(' ')}</div></details>` : ''}`;
  }
  // 🧠 His brain, slice 1 (mig 5146, game/CONCEPTS.md "The player's brain"): plain words on top — whose answer wins how
  // often — then the closest calls, then every concept with each layer's offer, where the number comes from (his own
  // row or his level's default), and the 🗄 DB · 🎮 Game · ⚙️ C++ chips + the machine states that play it.
  _brainHtml(esc, br, ix, name) {
    if (!br || !br.concepts) return `<span class="tx-dim">${esc(this._t('pp_brain_none'))}</span>`;
    const K = new Map((br.kinds || []).map(k => [k.code, k])), kt = (code) => (K.get(code) || {}).title || code;
    const cs = br.concepts, n = cs.length, by = (w) => cs.filter(c => c.winner === w).length;
    const rest = [['growing_up', 'pp_brain_rest_habit'], ['past_coach', 'pp_brain_rest_past']].map(([w, t]) => by(w) ? this._t(t, { n: by(w) }) : '').join('');
    const S = this.data.machine_states || [], M = new Map((this.data.machines || []).map(m => [m.id, m]));
    const SC = this.data.machine_state_concepts || [];
    const statesOf = (cid) => S.filter(st => st.concept_id === cid || SC.some(x => x.state_id === st.id && x.concept_id === cid))
      .map(st => `<button type="button" class="tx-link" data-tx="tab" data-v="machines">${esc(((M.get(st.machine_id) || {}).title || '') + ' → ' + st.title)}</button>`).join(' · ');
    const offer = (o) => `<span class="df-vs" title="${esc(o.own ? (o.source || '') : this._t('pp_brain_default'))}" style="${o.own ? 'font-weight:700;' : ''}">${esc(kt(o.kind) + ' ' + o.strength)}${o.trained ? ' · ' + esc(this._t('pp_brain_trained', { n: o.trained })) : ''}${o.own ? ' · ' + esc(o.source || this._t('pp_brain_own')) : ''}</span>`;
    const close = cs.slice(0, 5).map(c => { const cc = ix.concept.get(c.concept_id); const lose = (c.offers || []).filter(o => o.kind !== c.winner).sort((a, b) => b.strength - a.strength)[0];
      return `<div class="v">${cc ? this._conceptLink(cc, esc) : esc(String(c.concept_id))} — ${esc(this._t('pp_brain_beats', { win: kt(c.winner), ws: c.strength, lose: lose ? kt(lose.kind) : '—', ls: lose ? lose.strength : '—' }))}</div>`; }).join('');
    const all = cs.map(c => { const cc = ix.concept.get(c.concept_id); const st = statesOf(c.concept_id);
      return `<div class="df-act" style="padding:6px 0; border-top:1px solid rgba(127,127,127,.2);">
        <div>${cc ? this._conceptLink(cc, esc) : esc(String(c.concept_id))} → <b>${esc(kt(c.winner))}</b> ${esc(String(c.strength))}${c.runner_up != null ? ` <span class="tx-dim">(${esc(this._t('pp_brain_next', { n: c.runner_up }))})</span>` : ''}</div>
        <div style="margin:3px 0;">${(c.offers || []).map(offer).join(' ')}</div>
        ${cc ? this._whereHtml(cc, esc) : ''}${st ? `<div class="tx-dim" style="font-size:0.8rem;">${esc(this._t('pp_brain_state'))}: ${st}</div>` : ''}</div>`; }).join('');
    return `<div>${esc(this._t('pp_brain_lead', { name, band: (br.band || {}).title || '', coach: by('current_coach'), n, rest }))}</div>
      <div class="tx-dim" style="font-size:0.8rem; margin:2px 0 6px;">${esc((br.band || {}).plain || '')} · ${esc(this._t('pp_brain_note'))}</div>
      <div class="tx-dim" style="font-size:0.8rem;">${(br.kinds || []).map(k => `<b>${esc(k.title)}</b>: ${esc(k.plain)}`).join('<br>')}</div>
      <details style="margin-top:6px;"><summary>${esc(this._t('pp_brain_close'))}</summary>${close}</details>
      <details style="margin-top:4px;"><summary>${esc(this._t('pp_brain_all', { n }))}</summary>${all}</details>`;
  }
  async _loadPlayer(team, shirt) {
    const key = team + ':' + shirt;
    if (this.playerCache.has(key)) return;
    try {
      const res = await this.auth.fetch(`/api/tactic-plans/taxonomy/player?team=${team}&shirt=${shirt}`);
      this.playerCache.set(key, res.ok ? await res.json() : { ratings: [] });
    } catch (_) { this.playerCache.set(key, { ratings: [] }); }
    this._render();
  }

  // ── 🔀 State machines: the design doc for how a player thinks (game_machines / _states / _transitions,
  // migs 5038, 5041). Every behaviour concept lives in a state; ⚙️ Built = the game runs it, ✏️ Proposal =
  // designed, built into the engine from here one machine at a time. Grouped by moment (a sub-machine
  // without its own moment takes its parent's); none = every moment.
  _machinesHtml(esc) {
    const d = this.data, ix = this._index();
    const M = d.machines || [], S = d.machine_states || [], T = d.machine_transitions || [];
    const SC = d.machine_state_concepts || [];   // mig 5047: the concept cards that hang under a state
    const cardsOf = new Map();
    for (const r of SC) { if (!cardsOf.has(r.state_id)) cardsOf.set(r.state_id, []); cardsOf.get(r.state_id).push(r.concept_id); }
    const mById = new Map(M.map(m => [m.id, m])), sById = new Map(S.map(x => [x.id, x]));
    const statesOf = new Map(), subsOf = new Map(), arrowsOf = new Map();
    for (const x of S) { if (!statesOf.has(x.machine_id)) statesOf.set(x.machine_id, []); statesOf.get(x.machine_id).push(x); }
    for (const m of M) if (m.parent_state_id != null) { if (!subsOf.has(m.parent_state_id)) subsOf.set(m.parent_state_id, []); subsOf.get(m.parent_state_id).push(m); }
    for (const t of T) { if (!arrowsOf.has(t.machine_id)) arrowsOf.set(t.machine_id, []); arrowsOf.get(t.machine_id).push(t); }
    const momentOf = (m) => { for (let x = m, n = 0; x && n < 8; n++) { if (x.moment) return x.moment; const p = sById.get(x.parent_state_id); x = p && mById.get(p.machine_id); } return ''; };
    const chip = (st) => `<span class="tx-chip ${st === 'engine' ? 'on' : 'off'}" style="font-size:0.72rem;">${esc(this._t(st === 'engine' ? 'sm_built' : 'sm_proposal'))}</span>`;
    const card = (id) => { const c = id != null && ix.concept.get(id); return c ? ' · ' + this._conceptLink(c, esc) : ''; };
    const stName = (id) => { const x = id != null && sById.get(id); return x ? esc(x.title) : null; };
    const behaviours = (d.concepts || []).filter(c => (c.kind || 'behaviour') === 'behaviour');
    const used = new Set([...M.map(m => m.concept_id), ...S.map(x => x.concept_id), ...T.map(t => t.concept_id), ...SC.map(r => r.concept_id)].filter(v => v != null));
    const homeless = behaviours.filter(c => !used.has(c.id));
    const nb = M.filter(m => m.status === 'engine').length;
    let html = `<div class="tx-dim" style="font-size:0.85rem; margin:8px 0 6px; max-width:80ch;">${esc(this._t('sm_intro'))}</div>
      <div style="font-weight:700; margin:0 0 8px;">${esc(this._t('sm_cover', { h: behaviours.length - homeless.length, n: behaviours.length, b: nb, p: M.length - nb }))}</div>`;
    const moments = [['', this._t('sm_all')]].concat((d.moments || []).map(m => [m.code, m.title]), [['every', this._t('sm_every')]]);
    const cnt = (k) => M.filter(m => !k || (k === 'every' ? !momentOf(m) : momentOf(m) === k)).filter(m => this.smStatus === 'all' || m.status === this.smStatus).length;
    html += `<div class="tx-pills">` + moments.map(([k, l]) => `<button type="button" class="tx-pill ${this.smMoment === k ? 'on' : ''}" data-tx="smm" data-v="${k}">${esc(l)}<span class="n">${cnt(k)}</span></button>`).join('') + `</div>`;
    html += `<div class="tx-pills">` + [['all', 'sm_all'], ['engine', 'sm_f_engine'], ['design', 'sm_f_design']]
      .map(([k, l]) => `<button type="button" class="tx-pill ${this.smStatus === k ? 'on' : ''}" data-tx="sms" data-v="${k}">${esc(this._t(l))}</button>`).join('') + `</div>`;
    // Owner 11/28: "box with title of state machine. then cells in box with each state. lets just have the states and
    // leave out the details of the states but allow for hyper link popup." The box is the title + one cell per state;
    // tap the title or a state for everything else (sm-pop).
    // Owner 11/28: "can we show hierarchy in sub machines?" — a sub-machine sits INSIDE its parent's box, under the
    // state it runs in ("↳ inside <state>"); `inGroup` = the machines of the moment being drawn.
    const machine = (m, inGroup) => {
      const states = (statesOf.get(m.id) || []).filter(x => x.code !== 'asleep');   // every machine rests asleep: not a cell
      const kids = states.map(x => [x, (subsOf.get(x.id) || []).filter(sb => !inGroup || inGroup.has(sb.id))]).filter(([, k]) => k.length);
      const ps = sById.get(m.parent_state_id), pm = ps && mById.get(ps.machine_id);
      const outside = pm && (!inGroup || !inGroup.has(pm.id));   // its parent is drawn in another group
      let h = `<div class="sm-box${kids.length ? ' has-kids' : ''}" id="sm-${m.id}" data-st="${m.status}">
        ${outside ? `<div class="sm-up">${esc(this._t('sm_inside', { m: pm.title, s: ps.title }))}</div>` : ''}
        <button type="button" class="sm-title" data-sm-pop="m:${m.id}">${esc(m.title)}</button><div class="sm-cells">`;
      for (const x of states) {
        const nc = new Set([x.concept_id, ...(cardsOf.get(x.id) || [])].filter(v => v != null)).size;
        const na = (arrowsOf.get(m.id) || []).filter(t => t.to === x.id || t.from === x.id).length;
        const meta = [nc ? `🃏 ${nc}` : '', na ? `↗ ${na}` : ''].filter(Boolean).join('  ');   // cards · arrows (in or out)
        h += `<button type="button" class="sm-cell" data-st="${x.status}" data-sm-pop="s:${x.id}">${esc(x.title)}${(subsOf.get(x.id) || []).length ? ' <span class="sm-has">▾</span>' : ''}${meta ? `<span class="sm-meta">${meta}</span>` : ''}</button>`;
      }
      h += `</div>`;
      for (const [x, k] of kids)
        h += `<div class="sm-nest"><div class="sm-in">↳ ${esc(x.title)}</div><div class="sm-grid">${k.map(sb => machine(sb, inGroup)).join('')}</div></div>`;
      return h + `</div>`;
    };
    // the popup's body for a machine or a state — every detail the box no longer shows
    this._smPopHtml = (key) => {
      const [kind, idStr] = key.split(':'), id = Number(idStr);
      const card = (cid) => { const c = cid != null && ix.concept.get(cid); return c ? this._conceptLink(c, esc) : ''; };
      if (kind === 'm') {
        const m = mById.get(id); if (!m) return '';
        const ps = sById.get(m.parent_state_id), pm = ps && mById.get(ps.machine_id);
        const arrows = arrowsOf.get(m.id) || [];   // every arrow: from → to, why, its card
        return `<h3>${esc(m.title)}</h3><div class="sm-sub">${chip(m.status)} ${esc(this._t('m_scope_' + m.scope))}${m.engine ? ` · <span class="tx-code">${esc(m.engine)}</span>` : ''}</div>`
          + (m.note ? `<p>${esc(m.note)}</p>` : '')
          + (pm ? `<p class="sm-sub">${esc(this._t('sm_inside', { m: pm.title, s: ps.title }))}</p>` : '')
          + (m.concept_id != null ? `<p>${card(m.concept_id)}</p>` : '')
          + (arrows.length ? `<div class="sm-sub">${esc(this._t('m_arrows'))}</div><ul>` + arrows.map(t =>
              `<li><strong>${t.from != null && sById.get(t.from) ? esc(sById.get(t.from).title) : esc(this._t('m_any'))} → ${t.to != null && sById.get(t.to) ? esc(sById.get(t.to).title) : esc(this._t('m_leaves'))}</strong>: ${esc(t.label)}${t.concept_id != null ? ' · ' + card(t.concept_id) : ''}</li>`).join('') + `</ul>` : '');
      }
      const x = sById.get(id); if (!x) return '';
      const m = mById.get(x.machine_id);
      const into = (arrowsOf.get(x.machine_id) || []).filter(t => t.to === x.id);
      const out = (arrowsOf.get(x.machine_id) || []).filter(t => t.from === x.id);
      const cards = [x.concept_id].concat(cardsOf.get(x.id) || []).filter(v => v != null);
      const subs = subsOf.get(x.id) || [];
      return `<h3>${esc(x.title)}</h3><div class="sm-sub">${chip(x.status)} ${m ? esc(m.title) : ''}${x.engine ? ` · <span class="tx-code">${esc(x.engine)}</span>` : ''}</div>`
        + (into.length ? `<div class="sm-sub">${esc(this._t('m_arrows'))} ↘</div><ul>` + into.map(t => `<li>${t.from != null && sById.get(t.from) ? '<strong>' + esc(sById.get(t.from).title) + ' →</strong> ' : ''}${esc(t.label)}${t.concept_id != null ? ' · ' + card(t.concept_id) : ''}</li>`).join('') + `</ul>` : '')
        + (out.length ? `<div class="sm-sub">${esc(this._t('m_arrows'))} ↗</div><ul>` + out.map(t => `<li><strong>→ ${t.to != null && sById.get(t.to) ? esc(sById.get(t.to).title) : esc(this._t('m_leaves'))}</strong>: ${esc(t.label)}${t.concept_id != null ? ' · ' + card(t.concept_id) : ''}</li>`).join('') + `</ul>` : '')
        + (cards.length ? `<div class="sm-sub">${esc(this._t('sm_cards'))}</div><div class="sm-cards">${[...new Set(cards)].map(card).join('')}</div>` : '')
        + (subs.length ? `<div class="sm-sub">${esc(this._t('sm_col_more'))}</div>` + subs.map(sb => `<button type="button" class="sm-title" data-sm-pop="m:${sb.id}">${esc(sb.title)}</button>`).join('') : '');
    };
    html += `<div class="sm-pop" hidden><div class="sm-pop-box"><button type="button" class="sm-pop-x" data-sm-pop="x">×</button><div class="sm-pop-body"></div></div></div>`;
    // THE ROOT (owner 11/28: "it would also start with the same state machine that tracks possession at top?"):
    // his possession read, alone at the top; each of its states leads into the moment it opens.
    const ROOT = { out_of_possession: ['theirs'], to_defend: ['theirs-won'], in_possession: ['ours'], to_attack: ['ours-won'], set_piece: ['dead-ours', 'dead-theirs'] };
    const pr = M.find(x => x.code === 'possession-read');
    if (pr) {   // owner 11/28: "why not show all states on whose ball is it? dont hide stuff" — always, every view
      const secOf = (code) => Object.keys(ROOT).find(k => ROOT[k].includes(code));
      html += `<div class="sm-box sm-rootbox" data-st="${pr.status}"><button type="button" class="sm-title" data-sm-pop="m:${pr.id}">${esc(pr.title)}</button><div class="sm-cells">`
        + (statesOf.get(pr.id) || []).filter(x => x.code !== 'asleep').map(x => {
            const sec = secOf(x.code);
            const lit = this.smMoment && sec === this.smMoment;   // owner 11/28: one Possession box — the picked moment's state lit
            return `<button type="button" class="sm-cell${lit ? ' on' : this.smMoment ? ' off' : ''}" data-st="${x.status}" ${sec ? `data-sm-sec="${sec}"` : `data-sm-pop="s:${x.id}"`}>${esc(x.title)}${sec ? ` <span class="sm-has">→ ${esc(((d.moments || []).find(mm => mm.code === sec) || {}).title || sec)}</span>` : ''}</button>`;
          }).join('') + `</div></div>`;
    }
    for (const [k, l] of moments.slice(1)) {
      if (this.smMoment && this.smMoment !== k) continue;
      const list = M.filter(m => m !== pr && (k === 'every' ? !momentOf(m) : momentOf(m) === k) && (this.smStatus === 'all' || m.status === this.smStatus));
      if (!list.length) continue;
      // top of the tree: a machine whose parent machine is not in this group; the rest nest inside
      const inGroup = new Set(list.map(m => m.id));
      // nothing hidden (owner 11/28): the machines this moment's machines run INSIDE are drawn too (all their states),
      // up the chain, so the tree reads from the top — e.g. What is his job right now? → Press → approach → run in
      for (let grew = true; grew;) {
        grew = false;
        for (const id of [...inGroup]) {
          const ps = sById.get((mById.get(id) || {}).parent_state_id);
          if (ps && ps.machine_id !== pr?.id && !inGroup.has(ps.machine_id)) { inGroup.add(ps.machine_id); grew = true; }
        }
      }
      // the chain a player goes through (owner 11/28: "i thought the next thing is they go into their generic shape?"):
      // Possession (the box at the top) → Shape → Formation → Role — Shape and Formation head every moment's section
      if (k !== 'every') for (const code of ['decisions-hold_block', 'formation']) { const mm = M.find(x => x.code === code); if (mm) inGroup.add(mm.id); }
      const CHAIN = ['decisions-hold_block', 'formation', 'role'];
      const rank = (m) => { const i = CHAIN.indexOf(m.code); return i < 0 ? 99 : i; };
      const top = M.filter(m => inGroup.has(m.id)).filter(m => { const ps = sById.get(m.parent_state_id); return !ps || !inGroup.has(ps.machine_id); })
        .sort((a, b) => rank(a) - rank(b));
      // the root (owner 11/28: "on out of possession technically we need to know we don't have ball right so that
      // would be at top?" · "same with in possession?"): each moment IS a state of his possession read
      html += `<div class="tx-moment" id="sm-sec-${k}">${esc(l)}</div><div class="sm-grid">` + top.map(m => machine(m, inGroup)).join('') + `</div>`;
    }
    html += homeless.length
      ? `<details open style="margin-top:12px;"><summary class="tx-principle" style="cursor:pointer;">${esc(this._t('sm_homeless', { n: homeless.length }))}</summary>
          <div style="font-size:0.85rem; line-height:1.8;">${homeless.map(c => this._conceptLink(c, esc)).join(' · ')}</div></details>`
      : `<div class="tx-dim" style="margin-top:12px;">${esc(this._t('sm_homeless_none'))}</div>`;
    const all = d.concepts || [];
    html += `<div class="tx-dim" style="font-size:0.8rem; margin-top:6px; max-width:80ch;">${esc(this._t('sm_not_machines', { s: all.filter(c => c.kind === 'style').length, c: all.filter(c => c.kind === 'call').length }))}</div>`;
    return html;
  }

  // ── 🧱 Classes (mig 5065; owner 11/28: "each interpretation is a class … with vars and methods … inheritance … the
  // players are classes too"): plan classes (formations → interpretations → coaches) and player classes (archetypes →
  // individuals). Each box: who it is from, what it SETS, what it INHERITS (and from which class), who uses it.
  _classesHtml(esc) {
    const d = this.data, ix = this._index();
    const C = d.plan_player_classes || [], byId = new Map(C.map(c => [c.id, c]));
    const V = d.class_vars || [], Mt = d.class_methods || [];
    const chain = (c) => { const out = []; for (let x = c, n = 0; x && n < 12; n++) { out.push(x); x = byId.get(x.parent_id); } return out; };
    const key = (r, k) => (r.position || '') + '|' + r[k];
    const vs = this.clsVs || '';
    const resolve = (c, rows, k) => {   // most specific wins: walk from the root down, children overwrite; in each class
      const res = new Map();            // its any-formation rows, then its rows against the formation we face (mig 5083)
      for (const x of chain(c).reverse()) {
        const mine = rows.filter(r => r.class_id === x.id && (!r.against || r.against === vs));
        for (const r of mine.filter(r => !r.against).concat(mine.filter(r => r.against))) res.set(key(r, k), Object.assign({ from: x }, r));
      }
      return [...res.values()];
    };
    // the class for one numbered position of a plan: its own, else the nearest up its plan chain (Klopp uses Generic_433_9)
    const slotClassOf = (plan, slot) => { for (const x of chain(plan)) { const s = C.find(z => z.kind === 'slot' && z.plan_id === x.id && z.slot === slot && !z.variant); if (s) return s; } return null; };
    const variantsOf = (sc) => sc ? C.filter(z => z.kind === 'slot' && z.plan_id === sc.plan_id && z.slot === sc.slot && z.variant).sort((a, b) => a.sort_order - b.sort_order) : [];
    // the board slot a man stands in: his label first (a sheet numbered like another shape), then his number (= game_plan_board_slot)
    const boardSlot = (plan, label, slot) => { const b = (d.class_boards || {})[plan.formation] || []; const h = b.filter(x => x.label === label); return (h.find(x => x.slot === slot) || h[0] || {}).slot ?? slot; };
    const roleOf = (cls) => { const r = resolve(cls, V, 'var').find(x => x.var === 'role' && !x.against); return r ? C.find(z => z.code === r.value) : null; };
    // which variant a man plays (= game_slot_class): the one whose role he rates best in, else the first
    const variantFor = (sc, team, shirt, auto) => {
      const vs = variantsOf(sc); if (!vs.length) return sc;
      const sheet = (d.class_players || []).find(q => q.team === team && q.shirt === shirt);   // the team sheet's call wins (mig 5088)
      if (!auto && sheet && sheet.slot_class_id) { const v = vs.find(x => x.id === sheet.slot_class_id); if (v) return v; }
      const PRx = d.class_player_roles || [];
      const score = (v) => { const rc = roleOf(v); const r = rc && PRx.find(q => q.team === team && q.shirt === shirt && q.role_id === rc.id); return r ? r.proficiency : -1; };
      return vs.reduce((best, v) => score(v) > score(best) ? v : best, vs[0]);
    };
    const pos = (p) => p ? `<span class="cls-pos">${esc(p.replace('#', ' ·'))}</span>` : `<span class="cls-pos all">${esc(this._t('cls_methods_team'))}</span>`;
    const val = (v) => typeof v === 'object' && v !== null ? Object.entries(v).map(([a, b]) => `${a} ${b}`).join(', ') : String(v);
    const card = (cid) => { const c = cid != null && ix.concept.get(cid); return c ? ' · ' + this._conceptLink(c, esc) : ''; };
    const varLabel = (r) => r.var.startsWith('knows:') ? this._t('cls_knows') + ' ' + (r.note || r.var.slice(6)) : r.var.replace(/_/g, ' ');
    const L = d.class_links || [], TG = d.class_tags || [];
    const tagsOf = (c) => TG.filter(t => t.class_id === c.id).map(t => t.tag);
    const linksHtml = (c) => {
      const out = L.filter(l => l.from === c.id).map(l => ({ l, other: byId.get(l.to), dir: 'out' }))
        .concat(L.filter(l => l.to === c.id).map(l => ({ l, other: byId.get(l.from), dir: 'in' })));
      const tags = tagsOf(c);
      if (!out.length && !tags.length) return '';
      return `<div class="cls-links">${tags.map(t => `<button type="button" class="cls-tag" data-tx="clstag" data-v="${esc(t)}">${esc(t.replace('ar:', '🇦🇷 '))}</button>`).join('')}`
        + out.filter(o => o.other).map(o => `<span class="cls-link">${esc(this._t('cls_link_' + o.l.kind + (o.dir === 'in' && (o.l.kind === 'plays_like' || o.l.kind === 'defined_against') ? '_in' : '')))} <a href="#" data-cls-jump="${o.other.id}">${esc(o.other.title)}</a>${o.l.note ? ` <span class="cls-note">(${esc(o.l.note)})</span>` : ''}</span>`).join('') + `</div>`;
    };
    // ── each class as a list of typed members, like code (owner 11/28: "fine with list of vars and methods but your display
    // is confusing" · "methods would have return type, method name and params"). Signatures: game_class_member_types.
    const MT = d.class_member_types || [];
    const sig = (kind, name) => MT.find(m => m.kind === kind && (m.name === name || (m.name.endsWith(':') && name.startsWith(m.name)))) || {};
    const camel = (n) => n.replace(/_([a-z])/g, (_, ch) => ch.toUpperCase());
    const posP = (p) => p ? `<span class="cls-l-pos">${esc(p.replace('#', '·'))}.</span>` : '';
    const varLine = (r, fromTitle) => {
      const t = sig('var', r.var);
      let name = camel(r.var), value = val(r.value);
      if (r.var.startsWith('knows:')) { const cd = ix.concept.get(Number(r.var.slice(6))); name = 'knows'; value = `${r.value}%`; return line(t.type, posP(r.position) + esc(name) + `[${cd ? this._conceptLink(cd, esc) : esc(r.note || r.var.slice(6))}]`, esc(value), '', fromTitle); }
      if (r.var.startsWith('demand:')) return line(t.type, posP(r.position) + 'demand[' + esc(r.var.slice(7)) + ']', esc(value), '', fromTitle);
      if (r.var === 'role') { const rc = C.find(z => z.code === r.value); return line(t.type, posP(r.position) + 'role', rc ? `<a href="#" data-cls-jump="${rc.id}">${esc(rc.title)}</a>` : esc(value), r.note, fromTitle); }
      if (r.var === 'spot') value = `(${r.value.x}, ${r.value.y})`;
      // a Shape is a formation in the catalogue (owner 11/28: "so oopShape is type Shape?") — it opens that family
      if (t.type === 'Shape' && typeof r.value === 'string') {
        const fam = (d.formation_families || []).find(f => f.code === r.value || f.title === r.value)
                 || (d.formation_families || []).find(f => r.value.startsWith(f.code + ' '));
        if (fam) return line(t.type, posP(r.position) + esc(name), `<button type="button" class="tx-link" data-tx-open="family" data-k="${fam.id}">${esc(r.value)}</button>`, r.note, fromTitle);
      }
      // a Pitch line (mig 5081): how it is set + what it comes to, measured from their goal ("30 yards out")
      const fromGoal = (m) => this._t('cls_from_goal', { m: Math.round(m * 10) / 10, yd: Math.round(m / 0.9144) });
      if (r.value && typeof r.value === 'object' && 'expr' in r.value) {
        const ex = /^[\d.]+$/.test(r.value.expr) ? `${r.value.expr} m` : r.value.expr;
        return line(t.type, posP(r.position) + esc(name), esc(ex), [r.value.m != null && r.var !== 'length' ? fromGoal(r.value.m) : '', r.note].filter(Boolean).join(' — '), fromTitle);
      }
      // a list of men (mig 5116): "their 6 or their 8" — he takes the ball-side one
      if (Array.isArray(r.value)) return line(t.type, posP(r.position) + esc(name), esc(r.value.join(' or ')), [r.note, r.against ? 'vs ' + r.against : ''].filter(Boolean).join(' — '), fromTitle);
      // a man (or men) of theirs: directOpponent = their LB (derived from the boards, or the coach's call)
      if (r.value && typeof r.value === 'object' && 'their' in r.value) {
        const who = Array.isArray(r.value.their) ? (r.value.their.length ? r.value.their.map(x => 'their ' + x).join(', ') : '—') : 'their ' + r.value.their;
        return line(t.type, posP(r.position) + esc(name), esc(who), [r.value.m != null ? this._t('cls_m_apart', { m: r.value.m }) : '', r.note, r.source === 'derived' ? 'derived' : '', r.against ? 'vs ' + r.against : ''].filter(Boolean).join(' — '), fromTitle);
      }
      // a pointer at another class's member: lineOfEngagement = Pitch.halfwayLine
      if (r.value && typeof r.value === 'object' && r.value.ref) {
        const rc = C.find(z => z.code === r.value.ref), tv = V.find(z => rc && z.class_id === rc.id && z.var === r.value.var);
        const ref = `${rc ? rc.title : r.value.ref}.${camel(r.value.var)}`;
        return line(t.type, posP(r.position) + esc(name), rc ? `<a href="#" data-cls-jump="${rc.id}">${esc(ref)}</a>` : esc(ref),
          [tv && tv.value && tv.value.m != null ? fromGoal(tv.value.m) : '', r.note].filter(Boolean).join(' — '), fromTitle);
      }
      const unit = t.unit && r.var === 'line_depth' ? `${t.unit} (≈${Math.round(Number(r.value) * 1.05)} m)` : '';
      return line(t.type, posP(r.position) + esc(name), esc(value), [unit, r.note, r.against ? 'vs ' + r.against : ''].filter(Boolean).join(' — '), fromTitle);
    };
    const methLine = (r, fromTitle) => {
      const t = sig('method', r.method), cd = r.concept_id != null && ix.concept.get(r.concept_id);
      return line(t.type, posP(r.position) + esc(camel(r.method)) + `<span class="cls-l-par">(${esc(t.params || '')})</span>`, '→ ' + esc(r.how) + (cd ? ' ' + `[${this._conceptLink(cd, esc)}]` : ''), '', fromTitle, true);
    };
    function line(type, name, value, note, fromTitle, isMethod) {
      return `<div class="cls-l${fromTitle ? ' inh' : ''}"><span class="cls-l-type">${esc(type || '')}</span><span class="cls-l-name">${name}</span>`
        + `<span class="cls-l-val">${isMethod ? '' : '= '}${value}</span><span class="cls-l-note">${[note, fromTitle ? 'from ' + fromTitle : ''].filter(Boolean).map(x => '// ' + esc(x)).join(' ')}</span></div>`;
    }
    const memberList = (c, vars, meths, own) => {
      const ownV = vars.filter(own), ownM = meths.filter(own), inhV = vars.filter(r => !own(r)), inhM = meths.filter(r => !own(r));
      // a plan's slots that no class in the chain moved inherit their spot from the formation board
      const boardCode = c.kind === 'slot' ? c.formation : null;
      const board = boardCode ? ((d.class_boards || {})[boardCode] || []).filter(b => b.slot === c.slot) : [];
      const moved = vars.some(r => r.var === 'spot');
      const boardLines = [...board].filter(() => !moved)
        .map(b => line('Spot', 'spot', `(${b.x}, ${b.y})`, '', this._t('cls_the_board', { code: boardCode })));
      let h = '';
      if (ownV.length) h += `<div class="cls-t">${esc(this._t('cls_vars'))}</div>` + ownV.map(r => varLine(r)).join('');
      if (ownM.length) h += `<div class="cls-t">${esc(this._t('cls_methods'))}</div>` + ownM.map(r => methLine(r)).join('');
      const n = inhV.length + inhM.length + boardLines.length;
      if (n) {
        const froms = [...new Set([...inhV, ...inhM].map(r => r.from.title).concat(boardLines.length ? [this._t('cls_the_board', { code: boardCode })] : []))];
        h += `<details class="cls-inh"${!ownV.length && !ownM.length ? ' open' : ''}><summary>${esc(this._t('cls_inherited_fold', { n, from: froms.join(', ') }))}</summary>`
          + inhV.map(r => varLine(r, r.from.title)).join('') + boardLines.join('') + inhM.map(r => methLine(r, r.from.title)).join('') + `</details>`;
      }
      return h;
    };
    const box = (c) => {
      const vars = resolve(c, V, 'var'), meths = resolve(c, Mt, 'method');
      const own = (r) => r.from === c;
      const vRow = (r) => `<tr class="${own(r) ? 'own' : 'inh'}"><td>${pos(r.position)}</td><td>${esc(varLabel(r))}</td><td>${esc(r.var.startsWith('knows:') ? r.value + '%' : val(r.value))}${r.note && !r.var.startsWith('knows:') ? ` <span class="cls-note">${esc(r.note)}</span>` : ''}</td><td class="cls-from">${own(r) ? '' : esc(this._t('cls_inherited', { cls: r.from.title }))}</td></tr>`;
      const mRow = (r) => `<tr class="${own(r) ? 'own' : 'inh'}"><td>${pos(r.position)}</td><td>${esc(r.method.replace(/_/g, ' '))}()</td><td>${esc(r.how)}${card(r.concept_id)}</td><td class="cls-from">${own(r) ? '' : esc(this._t('cls_inherited', { cls: r.from.title }))}</td></tr>`;
      const PR = d.class_player_roles || [], players = d.class_players || [];
      const used = c.kind === 'plan' ? (d.class_teams || []).filter(t => t.class_id === c.id).map(t => t.team)
                 : c.kind === 'role' ? PR.filter(r => r.role_id === c.id).map(r => { const p = players.find(q => q.team === r.team && q.shirt === r.shirt); return p ? `${p.name} ${r.proficiency}` : ''; }).filter(Boolean)
                 : players.filter(p => p.class_id === c.id).map(p => `${p.name} (${p.team})`);
      // a named man: the roles he can play (pointers, with proficiency) and which one is current — what his slot asks for
      let rolesHtml = '';
      const named = c.kind === 'player' ? players.filter(p => p.class_id === c.id) : [];
      if (named.length === 1) {
        const p = named[0], team = (d.class_teams || []).find(t => t.team === p.team), plan = team && byId.get(team.class_id);
        let asked = null, sc0 = null, sc = null;
        if (plan) {
          sc0 = slotClassOf(plan, boardSlot(plan, p.position, p.slot)); sc = variantFor(sc0, p.team, p.shirt);
          const hit = sc && resolve(sc, V, 'var').find(r => r.var === 'role' && !r.against);
          asked = hit && C.find(x => x.code === hit.value);
        }
        const mine = PR.filter(r => r.team === p.team && r.shirt === p.shirt).sort((a, b) => b.proficiency - a.proficiency);
        // every role is pointed at (mig 5073): curated + experienced always shown, then his best derived; the rest folded
        const chip = (r) => {
          const rc = byId.get(r.role_id); if (!rc) return '';
          const cur = asked && asked.id === rc.id;
          return `<span class="cls-role ${r.source || ''}${cur ? ' cur' : ''}" title="${esc(this._t('cls_src_' + (r.source || 'curated')))}">${esc(rc.title)} <b>${r.proficiency}</b>${cur ? ' · ' + esc(this._t('cls_current')) : ''}</span>`;
        };
        const known = mine.filter(r => r.source !== 'derived'), der = mine.filter(r => r.source === 'derived');
        const curDer = asked ? der.filter(r => r.role_id === asked.id) : [];
        const shown = [...known, ...der.slice(0, 5), ...curDer.filter(r => !der.slice(0, 5).includes(r))];
        const rest = mine.filter(r => !shown.includes(r));
        rolesHtml = `<div class="cls-t">${esc(this._t('cls_roles'))}</div><div class="cls-roles">` + shown.map(chip).join('')
          + (rest.length ? `<details class="cls-more"><summary>+${rest.length}</summary><div class="cls-roles">${rest.map(chip).join('')}</div></details>` : '') + `</div>` + (() => {   // his understanding of his slot in every plan (mig 5075): the slot's cards × what he knows × familiarity
            const U = (d.class_understanding || []).filter(u => u.team === p.team && u.shirt === p.shirt).sort((a, b) => b.understanding - a.understanding);
            if (!U.length) return '';
            return `<div class="cls-t">${esc(this._t('cls_understands'))}</div><div class="cls-roles">` + U.map(u => {
              const pl = byId.get(u.plan_id), wk = u.weakest != null && ix.concept.get(u.weakest);
              const own = plan && pl && pl.id === plan.id;
              return `<span class="cls-role${own ? ' cur' : ''}" title="${esc(this._t('cls_weakest', { card: wk ? wk.title : '', pct: u.weakest_pct }))}">${esc(pl ? pl.title : '')} <b>${u.understanding}</b>${own ? ' · ' + esc(this._t('cls_his_plan')) : ''}</span>`;
            }).join('') + `</div>`;
          })()
          + (variantsOf(sc0).length ? `<div class="cls-used">${esc(this._t('cls_sheet'))} <select class="cls-sheet" data-team="${esc(p.team)}" data-shirt="${p.shirt}">`
              + `<option value="">${esc(this._t('cls_sheet_auto', { v: variantFor(sc0, p.team, p.shirt, true).title }))}</option>`
              + variantsOf(sc0).map(v => `<option value="${v.id}"${p.slot_class_id === v.id ? ' selected' : ''}>${esc(v.title)}</option>`).join('')
              + `</select></div>` : '')
          + (asked ? `<div class="cls-used">${esc(this._t('cls_asked', { plan: plan.title, role: asked.title }))}${mine.some(r => r.role_id === asked.id) ? '' : ' ' + esc(this._t('cls_not_his'))}</div>` : '');
      }
      const kids = c._flat || c.kind === 'slot' ? [] : C.filter(x => x.parent_id === c.id);
      // a position's variants (Klopp's 9: Firmino / Origi) sit inside it, each with the men who would play it
      let variantsHtml = '';
      if (c.kind === 'slot' && !c.variant && !c._flat) {
        const vs = variantsOf(c);
        if (vs.length) {
          const plan = byId.get(c.plan_id), teams = (d.class_teams || []).filter(t => chain(byId.get(t.class_id) || {}).some(x => x.id === plan.id));
          const men = (d.class_players || []).filter(p => teams.some(t => t.team === p.team) && p.class_id);
          variantsHtml = `<div class="cls-t">${esc(this._t('cls_variants'))}</div><div class="cls-kids">` + vs.map(v => {
            const rate = (p) => { const rc = roleOf(v), r = rc && (d.class_player_roles || []).find(q => q.team === p.team && q.shirt === p.shirt && q.role_id === rc.id); return r ? r.proficiency : 0; };
            const who = men.filter(p => { const tp = byId.get((teams.find(t => t.team === p.team) || {}).class_id); if (!tp) return false;
              if (!p.slot) return rate(p) >= 60 && variantFor(c, p.team, p.shirt).id === v.id;   // the bench: a man who really plays that role
              const s0 = slotClassOf(tp, boardSlot(tp, p.position, p.slot)); return s0 && s0.id === c.id && variantFor(s0, p.team, p.shirt).id === v.id; })
              .map(p => Object.assign({}, p, { name: `${p.name}${p.slot ? '' : ' (bench)'} ${rate(p)}` }));
            return box(Object.assign({}, v, { _flat: true }))
              .replace(/<\/div>\s*$/, (who.length ? `<div class="cls-used">${esc(this._t('cls_picked_by'))} ${who.map(p => esc(p.name)).join(' · ')}</div>` : '') + '</div>');
          }).join('') + `</div>`;
        }
      }
      // a plan's numbered positions: its own slot classes bright; the ones it just uses from a parent plan folded
      let slotsHtml = '';
      if (c.kind === 'plan' && !c._flat) {
        const board = [...((d.class_boards || {})[c.formation] || [])].sort((a, z) => a.slot - z.slot);
        const cells = board.map(b => slotClassOf(c, b.slot)).filter(Boolean).map(sc => sc.plan_id === c.id
          ? box(sc)
          : `<details class="cls-inh cls-slot-use"><summary>${esc(String(sc.number ?? sc.slot))} · ${esc(this._t('cls_uses', { cls: sc.title }))}</summary>${box(Object.assign({}, sc, { _flat: true }))}</details>`);
        if (cells.length) slotsHtml = `<div class="cls-t">${esc(this._t('cls_slots'))}</div><div class="cls-slots">${cells.join('')}</div>`;
      }
      return `<div class="cls-box" id="cls-${c.id}" data-kind="${c.kind}">
          <div class="cls-h">${esc(c.title)}${c.parent_id ? ` <span class="cls-ext">${esc(this._t('cls_extends'))} ${esc(byId.get(c.parent_id).title)}</span>` : ''}</div>
          ${c.source || c.kind === 'plan' || c.formation ? `<div class="sm-sub">${c.source ? esc(c.source) : c.kind === 'plan' ? esc(this._t('cls_no_source')) : ''}${c.formation ? ' · ' + esc(c.formation) : ''}</div>` : ''}
          ${c.note ? `<div class="sm-sub">${esc(c.note)}</div>` : ''}
          ${memberList(c, vars, meths, own)}
          ${slotsHtml}
          ${variantsHtml}
          ${rolesHtml}
          ${linksHtml(c)}
          ${used.length ? `<div class="cls-used">${esc(this._t('cls_used_by'))} ${used.length > 12 ? used.length : used.map(esc).join(' · ')}</div>` : ''}
          ${kids.length ? `<div class="cls-kids">${kids.map(box).join('')}</div>` : ''}
        </div>`;
    };
    let html = `<div class="tx-dim" style="font-size:0.85rem; margin:8px 0 12px; max-width:85ch;">${esc(this._t('cls_intro'))}</div>`;
    const allTags = [...new Set(TG.map(t => t.tag))].sort((a, b) => (parseInt(a.replace(/\D/g, '')) - parseInt(b.replace(/\D/g, ''))) || a.localeCompare(b));
    html += `<div class="tx-pills"><button type="button" class="tx-pill ${!this.clsTag ? 'on' : ''}" data-tx="clstag" data-v="">${esc(this._t('cls_tree'))}</button>`
      + `<span class="tx-dim" style="font-size:0.75rem; align-self:center;">${esc(this._t('cls_by_number'))}:</span>`
      + allTags.map(t => `<button type="button" class="tx-pill ${this.clsTag === t ? 'on' : ''}" data-tx="clstag" data-v="${esc(t)}">${esc(t.replace('ar:', '🇦🇷 '))}<span class="n">${TG.filter(x => x.tag === t).length}</span></button>`).join('') + `</div>`;
    // the formation we face: plans show what they do against it (owner 11/28: "they always have diff defense depending on opponent formation")
    html += `<div class="tx-pills"><span class="tx-dim" style="font-size:0.75rem; align-self:center;">${esc(this._t('cls_vs'))}:</span>`
      + ['', ...(d.class_against || [])].map(f => `<button type="button" class="tx-pill ${vs === f ? 'on' : ''}" data-tx="clsvs" data-v="${esc(f)}">${esc(f || this._t('cls_vs_any'))}</button>`).join('')
      + `</div><div class="tx-dim" style="font-size:0.78rem; margin:-4px 0 10px;">${esc(this._t('cls_vs_note'))}</div>`;
    if (this.clsTag) {   // every class with this tag, wherever it sits in the tree (one parent, many tags)
      const hit = C.filter(c => tagsOf(c).includes(this.clsTag));
      return html + `<div class="tx-dim" style="font-size:0.82rem; margin:4px 0 10px;">${esc(this._t('cls_tag_intro', { tag: this.clsTag }))}</div><div class="cls-grid">`
        + hit.map(c => { const saved = c; return box(Object.assign({}, saved, { _flat: true })); }).join('') + `</div>`;
    }
    for (const k of ['pitch', 'plan', 'role', 'player']) {
      html += `<div class="tx-moment">${esc(this._t('cls_kind_' + k))}</div><div class="cls-grid">` + C.filter(c => c.kind === k && !c.parent_id).map(box).join('') + `</div>`;
    }
    return html;
  }

  // ── 🧭 How players learn — the design model (owner 11/27), every word message_templates
  // kind 'taxonomy' tiers lm_intro, lm_s<n>_h / lm_s<n>_b (sections run until a heading is missing).
  _learningHtml(esc) {
    let html = `<div class="tx-dim" style="font-size:0.85rem; margin:8px 0 12px; max-width:80ch; white-space:pre-line;">${esc(this._t('lm_intro'))}</div>`;
    for (let n = 1; n < 40; n++) {
      const h = this._t(`lm_s${n}_h`);
      if (!h) break;
      html += `<div class="tx-principle">${esc(h)}</div><div style="font-size:0.88rem; max-width:80ch; white-space:pre-line; margin:0 0 14px;">${esc(this._t(`lm_s${n}_b`))}</div>`;
    }
    return html;
  }

  // ── 🧠 Concepts ────────────────────────────────────────────────────────
  _conceptsHtml(esc) {
    const d = this.data, all = d.concepts || [];
    const inMoment = all.filter(c => !this.moment || c.moment === this.moment);
    const count = (r) => inMoment.filter(c => r === 'all' || this._reach(c) === r).length;
    const moments = [['', this._t('moment_all'), all.length]].concat((d.moments || []).map(m => [m.code, m.title, all.filter(c => c.moment === m.code).length]))
      .map(([k, label, n]) => `<button type="button" class="tx-pill ${this.moment === k ? 'on' : ''}" data-tx="moment" data-v="${esc(k)}">${esc(label)}<span class="n">${n}</span></button>`).join('');
    const eo = this._engineOnly(), dups = this._dups();
    const reaches = ['all', 'played', 'placed', 'job', 'named']
      .map(r => `<button type="button" class="tx-pill ${this.reach === r ? 'on' : ''}" data-tx="reach" data-v="${r}">${r === 'all' ? '' : `<span class="tx-dot" data-reach="${r}"></span>`}${esc(this._t('reach_' + r))}<span class="n">${count(r) + (r === 'all' && !this.moment ? eo.length : 0)}</span></button>`).join('')
      + `<button type="button" class="tx-pill ${this.reach === 'engine' ? 'on' : ''}" data-tx="reach" data-v="engine"><span class="tx-dot" data-reach="engine"></span>${esc(this._t('reach_engine'))}<span class="n">${eo.length}</span></button>`
      + `<button type="button" class="tx-pill ${this.reach === 'dups' ? 'on' : ''}" data-tx="reach" data-v="dups">${esc(this._t('reach_dups'))}<span class="n">${dups.engine.length + dups.pairs.length}</span></button>`;
    const kinds = ['', 'behaviour', 'style', 'call']
      .map(k => `<button type="button" class="tx-pill ${this.kind === k ? 'on' : ''}" data-tx="kind" data-v="${k}">${esc(this._t(k ? 'kind_' + k : 'kind_all'))}<span class="n">${inMoment.filter(c => !k || c.kind === k).length}</span></button>`).join('');
    const legend = this._t('legend'), where = this._t('where_legend');
    const oop = this.moment === 'out_of_possession';
    if (oop && this.defView !== 'concepts') return `<div class="tx-pills">${moments}</div>` + this._defendingHtml(esc);
    return `<div class="tx-pills">${moments}</div>${oop ? this._defViewsRow(esc) : ''}<div class="tx-pills">${kinds}</div>${legend ? `<div class="tx-legend">${esc(legend)}</div>` : ''}<div class="tx-pills">${reaches}</div>
      ${where ? `<div class="tx-legend" style="margin:0 0 8px;">${esc(where)}</div>` : ''}
      <input type="search" class="tx-search" data-tx-search placeholder="${esc(this._t('search'))}" value="${esc(this.search)}">
      <div id="tx-concepts"></div>`;
  }

  // The list alone, so typing in the search box keeps its focus.
  _renderConceptList() {
    const el = this.find('#tx-concepts');
    if (!el || !this.data) return;
    const esc = (v) => this.escapeHtml(String(v == null ? '' : v));
    const d = this.data, q = this.search.trim().toLowerCase();
    const rules = {};
    for (const r of d.rules || []) rules[r.code] = r.label;
    if (this.reach === 'dups') { el.innerHTML = this._dupsHtml(esc); return; }
    const shown = (d.concepts || []).filter(c => (!this.moment || c.moment === this.moment) && (!this.kind || c.kind === this.kind)
      && this.reach !== 'engine' && (this.reach === 'all' || this._reach(c) === this.reach)
      && (!q || (c.title + ' ' + c.name + ' ' + (c.cue || '')).toLowerCase().includes(q)));
    const card = (c) => {
      const reach = this._reach(c);
      const fam = this._t('family_' + c.family) || c.family;
      const nb = (this._index().behOf.get(c.id) || []).length;
      return `<div class="tx-card" data-reach="${reach}" data-tx-open="concept" data-k="${c.id}">
        <div class="tx-title">${esc(c.title)}</div>
        <div class="tx-meta">${esc(this._t('reach_' + reach))} · ${esc(fam)}${c.kind && c.kind !== 'behaviour' ? ' · ' + esc(this._t('kind_' + c.kind)) : ''}${c.sources ? ' · ' + esc(this._t('sources', { n: c.sources })) : ''}</div>
        ${c.cue ? `<div class="tx-cue">${esc(c.cue)}</div>` : ''}
        ${c.books_any ? `<div class="tx-line">${esc(this._t('books_n', { n: c.books, a: c.books_any - c.books }))}</div>` : ''}
        ${reach === 'placed' ? `<div class="tx-line">${esc(this._t('placed_by', { rule: rules[c.rule] || c.rule }))}</div>` : ''}
        ${nb ? `<div class="tx-line">${esc(this._t('n_behaviours', { n: nb }))}</div>` : ''}
        ${this._whereHtml(c, esc)}
      </div>`;
    };
    // What the engine does under no catalogue name is part of the taxonomy too (owner 11/24).
    const eo = (this.reach === 'all' || this.reach === 'engine') && !this.moment
      ? this._engineOnly().filter(g => !q || (g.title + ' ' + g.what + ' ' + g.near.join(' ')).toLowerCase().includes(q)) : [];
    let html = `<div class="tx-dim" style="font-size:0.78rem; margin-top:8px;">${esc(this._t('count_all', { n: shown.length + eo.length, total: (d.concepts || []).length, e: this._engineOnly().length }))}</div>`;
    for (const m of d.moments || []) {
      const mine = shown.filter(c => c.moment === m.code);
      if (!mine.length) continue;
      html += `<div class="tx-moment">${esc(m.title)}</div>`;
      // A principle's own description sits under its heading. A sub-principle (game_principles.parent_id)
      // prints its parent's heading + description once, then its own heading indented under it.
      const groups = (d.principles || []).filter(p => p.moment === m.code).map(p => [p, mine.filter(c => c.principle_id === p.id)]);
      const known = new Set((d.principles || []).filter(p => p.moment === m.code).map(p => p.id));
      groups.push([{ title: this._t('no_principle') }, mine.filter(c => !known.has(c.principle_id))]);
      const shownParents = new Set();
      const desc = (p) => p.description ? `<div class="tx-dim" style="font-size:0.8rem; margin:-2px 0 6px; max-width:80ch;">${esc(p.description)}</div>` : '';
      for (const [p, list] of groups) {
        if (!list.length) continue;
        const par = p.parent_id != null && (d.principles || []).find(x => x.id === p.parent_id);
        if (par && !shownParents.has(par.id)) { shownParents.add(par.id); html += `<div class="tx-principle">${esc(par.title)}</div>${desc(par)}`; }
        html += `<div class="tx-principle"${par ? ' style="margin-left:14px; font-size:0.92em;"' : ''}>${esc(p.title)}</div>${desc(p)}<div class="tx-grid">${list.map(card).join('')}</div>`;
      }
    }
    if (eo.length) {
      const ix = this._index();
      html += `<div class="tx-moment">${esc(this._t('h_engine_only'))}</div><div class="tx-grid">` + eo.map(g => {
        const near = g.near.map(n => ix.byName.get(n)).filter(Boolean);
        return `<div class="tx-card" data-reach="${g.fudge ? 'fudge' : 'engine'}" data-tx-open="behaviour" data-k="${esc(g.behaviours[0].code)}">
          <div class="tx-title">${esc(g.title)}</div>
          <div class="tx-meta">${esc(g.fudge ? this._t('eo_fudge') : this._t('eo_unnamed', { n: g.behaviours.length }))}${g.behaviours[0].symbol ? ` · <span class="tx-code">${esc(g.behaviours[0].symbol)}</span>` : ''}</div>
          <div class="tx-cue">${esc(g.what)}</div>
          ${g.fudge ? '' : `<div class="tx-line">${near.length ? esc(this._t('eo_near')) + ' ' + near.map(c => this._conceptLink(c, esc)).join(', ') : esc(this._t('eo_none'))}</div>`}
          <div class="tx-where"><span class="tx-chip off">${esc(this._t('where_db'))}</span><span class="tx-chip on">${esc(this._t('where_game'))}</span><span class="tx-chip on">${esc(this._t('where_code'))}</span></div>
        </div>`;
      }).join('') + `</div>`;
    }
    el.innerHTML = html;
  }

  // The engine's behaviours no catalogue concept names, one entry per suggested name (two
  // behaviours given the same name are the same idea), fudges each their own.
  _engineOnly() {
    if (this._eo && this._eo.d === this.data) return this._eo.list;
    const groups = new Map(), list = [];
    const pretty = (n) => { const t = String(n || '').replace(/-/g, ' '); return t.charAt(0).toUpperCase() + t.slice(1); };
    for (const b of this.data.behaviours || []) {
      if (b.status === 'concept') continue;
      const near = (b.other || '').split(/,\s*/).filter(Boolean);
      if (b.status === 'fudge') { list.push({ title: pretty(b.code.replace(/_/g, '-')), what: b.what, behaviours: [b], near: [], fudge: true }); continue; }
      const key = b.suggested || b.code;
      if (!groups.has(key)) { groups.set(key, { title: pretty(key), what: b.what, behaviours: [], near: [], fudge: false }); list.push(groups.get(key)); }
      const g = groups.get(key);
      g.behaviours.push(b);
      for (const n of near) if (!g.near.includes(n)) g.near.push(n);
    }
    list.sort((a, b) => (a.fudge - b.fudge) || a.title.localeCompare(b.title));
    this._eo = { d: this.data, list };
    return list;
  }

  // Duplicate candidates, from evidence: an engine-only entry and the concepts it may already
  // be; and two concepts that one behaviour was judged to fit both of.
  _dups() {
    if (this._dp && this._dp.d === this.data) return this._dp.v;
    const ix = this._index(), pairs = new Map();
    for (const b of this.data.behaviours || []) {
      const a = b.concept_id != null ? ix.concept.get(b.concept_id) : null;
      if (!a) continue;
      for (const n of (b.other || '').split(/,\s*/).filter(Boolean)) {
        const o = ix.byName.get(n);
        if (!o || o.id === a.id) continue;
        const key = [Math.min(a.id, o.id), Math.max(a.id, o.id)].join('|');
        if (!pairs.has(key)) pairs.set(key, { a: a.id < o.id ? a : o, b: a.id < o.id ? o : a, n: 0 });
        pairs.get(key).n++;
      }
    }
    const v = { engine: this._engineOnly().filter(g => !g.fudge && g.near.some(n => ix.byName.has(n))),
                pairs: [...pairs.values()].sort((x, y) => y.n - x.n || x.a.title.localeCompare(y.a.title)) };
    this._dp = { d: this.data, v };
    return v;
  }

  _dupsHtml(esc) {
    const ix = this._index(), v = this._dups();
    if (!v.engine.length && !v.pairs.length) return `<p class="tx-dim">${esc(this._t('dup_none'))}</p>`;
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('dup_intro'))}</div>`;
    if (v.engine.length) html += `<div class="tx-h">${esc(this._t('dup_h_engine'))} <span class="tx-dim">${v.engine.length}</span></div>` + v.engine.map(g =>
      `<div class="tx-row" data-status="unnamed" data-tx-open="behaviour" data-k="${esc(g.behaviours[0].code)}">
        <div style="font-size:0.88rem;"><strong>${esc(g.title)}</strong> <span class="tx-dim">— ${esc(g.what)}</span></div>
        <div class="tx-meta">${esc(this._t('eo_near'))} ${g.near.map(n => ix.byName.get(n)).filter(Boolean).map(c => this._conceptLink(c, esc)).join(', ')}</div>
      </div>`).join('');
    if (v.pairs.length) html += `<div class="tx-h">${esc(this._t('dup_h_pairs'))} <span class="tx-dim">${v.pairs.length}</span></div>` + v.pairs.map(p =>
      `<div class="tx-row" data-status="concept" style="cursor:default;">
        <div style="font-size:0.88rem;">${this._conceptLink(p.a, esc)} <span class="tx-dim">↔</span> ${this._conceptLink(p.b, esc)}</div>
        <div class="tx-meta">${esc(this._t('dup_pair_why', { n: p.n }))}</div>
      </div>`).join('');
    return html;
  }

  // ── Always in step, with a timestamp (scripts/taxonomy/sync.py → taxonomy_sync) ──
  _ago(epoch, now) {
    const s = Math.max(0, Math.round(now - epoch));
    if (s < 90) return this._t('ago_s', { n: s });
    if (s < 5400) return this._t('ago_m', { n: Math.round(s / 60) });
    if (s < 86400) return this._t('ago_h', { n: Math.round(s / 3600) });
    return this._t('ago_at', { t: new Date(epoch * 1000).toLocaleString() });
  }
  _syncHtml(esc) {
    const y = this.data && this.data.sync;
    const btn = `<button type="button" class="tx-pill" data-tx="sync" ${this._syncing ? 'disabled' : ''}>${esc(this._t(this._syncing ? 'sync_wait' : 'sync_now'))}</button>`;
    if (!y || !y.checked_at) return `<div class="tx-sync"><span>${esc(this._t('sync_never'))}</span>${btn}</div>`;
    const when = this._ago(y.checked_at, y.now) + ' (' + new Date(y.checked_at * 1000).toLocaleTimeString() + ')';
    const main = y.in_sync ? this._t('sync_ok', { when, n: y.db_rows }) : this._t('sync_bad', { when });
    const diffs = Object.entries(y.diff || {}).filter(([, list]) => list && list.length)
      .map(([k, list]) => `<div class="d">${esc(this._t('sync_d_' + k, { list: list.join(', ') }))}</div>`).join('');
    const game = y.game_built_at ? `<div class="d">${esc(this._t(y.game_stale ? 'sync_game_stale' : 'sync_game_ok', { when: this._ago(y.game_built_at, y.now) }))}</div>` : '';
    return `<div class="tx-sync ${y.in_sync ? '' : 'bad'}"><span>${esc(main)}</span>${btn}${diffs}${game}</div>`;
  }
  // 🔄 Sync now: read it all again — every read checks the C++ against the database first.
  async _syncNow() {
    if (this._syncing) return;
    this._syncing = true;
    this._render();
    await this._load();
    this._syncing = false;
    this._render();
  }

  // ── 📜 Principles of play (migs 1929–1935) ──────────────────────────────
  // Owner 11/26: "find the ones that are same and put them linked in db … one offs we can have them" ·
  // "list the most popular principles sorted by pop" · "decide based on popularity or we can over ride".
  // Every source's principle in its own words → the common ground it is (same / part of / overlaps) →
  // popularity = sources that name it, schools = lineage roots. Sorted by popularity (the server's order).
  // 🗺 The map (mig 5265, owner 12/03: "make the map in db. then i can view on fh page" · "then we can debate the live map"):
  // every category of football, one row each, counted live by game_taxonomy_map() — listed / built in the engine / measured.
  _mapHtml(esc) {
    const M = this.data.map || [];
    const num = (v, tier) => v == null ? '' : `<span class="tx-chip">${esc(String(v))} ${esc(this._t(tier))}</span>`;
    return `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('map_intro'))}</div><div class="tx-map">`
      + M.map((c, i) => `<div class="tx-card tx-maprow" data-reach="${c.built ? 'played' : c.listed ? 'job' : 'named'}"${c.tab ? ` data-tx="tab" data-v="${esc(c.tab)}"` : ''}>
          <div><span class="tx-title">${i + 1}. ${esc(c.title)}</span> ${num(c.listed, 'map_listed')} ${num(c.built, 'map_built')} ${num(c.measured, 'map_measured')}</div>
          <div style="font-size:0.82rem; margin-top:2px;">${esc(c.definition)}${c.examples ? ` <span class="tx-dim">${esc(this._t('map_examples'))} ${esc(c.examples)}</span>` : ''}</div>
          <div class="tx-dim" style="font-size:0.78rem; margin-top:2px;">${esc(this._t('map_holds'))}: ${esc(c.holds)}${c.built_means ? ` · ${esc(this._t('map_built'))} = ${esc(c.built_means)}` : ''}</div>
          ${c.gap ? `<div style="font-size:0.78rem; margin-top:2px; color:#f59e0b;">${esc(this._t('map_gap'))}: ${esc(c.gap)}</div>` : ''}</div>`).join('')
      + `</div>`;
  }

  _principlesHtml(esc) {
    const d = this.data, all = d.play_principles || [];
    const levels = ['all', 'general', 'operational', 'fundamental', 'sub'];
    const n = (l) => l === 'all' ? all.length : all.filter(p => p.level === l).length;
    const pills = levels.map(l => `<button type="button" class="tx-pill ${this.plevel === l ? 'on' : ''}" data-tx="plevel" data-v="${l}">${esc(this._t('pl_' + l))}<span class="n">${n(l)}</span></button>`).join('')
      + `<button type="button" class="tx-pill ${this.plevel === 'sources' ? 'on' : ''}" data-tx="plevel" data-v="sources">${esc(this._t('tab_sources'))}<span class="n">${(d.all_sources || []).filter(x => x.p > 0).length}</span></button>`;   // 11/30: the topic's own sources (the global registry is 🏛 Sources)
    const nsrc = (d.sources || []).length, nent = (d.principle_entries || []).length;
    // 11/30 owner: "break them into the 4 phases … focus on the top defense ones, offense ones" — a moments row (All + the four,
    // game_play_principle_moments; a principle can sit in more than one), levels underneath; most-named first within each.
    const MO = [['', 'pm_all', '', all.length]].concat([['in_possession', '⚽ '], ['out_of_possession', '🛡 '], ['to_attack', '⚡ '], ['to_defend', '🔁 ']]
      .map(([code, icon]) => [code, null, icon, all.filter(p => (p.moments || []).includes(code)).length]));
    const mtitle = (code) => ((d.moments || []).find(m => m.code === code) || {}).title || code;
    if (this.pmoment == null) this.pmoment = '';
    const mpills = MO.map(([code, tier, icon, cnt]) => `<button type="button" class="tx-pill ${this.pmoment === code ? 'on' : ''}" data-tx="pmoment" data-v="${code}">${esc(tier ? this._t(tier) : icon + mtitle(code))}<span class="n">${cnt}</span></button>`).join('');
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('pr_intro', { s: nsrc, e: nent }))}</div><div class="tx-pills">${mpills}</div>`
      + `<div class="tx-pills sub">${pills}</div>${this.pmoment ? `<div class="tx-dim" style="font-size:0.8rem; margin:-4px 0 8px;">${esc(this._t('pm_note'))}</div>` : ''}`;
    if (this.plevel === 'federations') this.plevel = 'all';
    if (this.plevel === 'sources') return html + this._topicSourcesHtml(esc);
    const rows = (this.plevel === 'all' ? all : all.filter(p => p.level === this.plevel)).filter(p => !this.pmoment || (p.moments || []).includes(this.pmoment));
    // 12/03 owner: "the cards are too big. they should be compact. number, name, x sources. x concepts linked" — the rest
    // (other names, definition, schools, the concepts) is on the full-page sheet a tap opens.
    html += `<div class="tx-grid tx-grid-compact">` + rows.map((p, i) => {
      const verdict = p.verdict ? ` <span class="tx-chip on">${esc(this._t('pr_v_' + p.verdict))}</span>` : '';
      return `<div class="tx-card tx-pcard" data-reach="${p.verdict === 'reject' ? 'named' : p.concepts ? 'played' : 'named'}" data-tx-open="principle" data-k="${esc(p.code)}">
        <span class="tx-title">${i + 1}. ${esc(p.title)}</span>${verdict}
        <span class="tx-dim">${esc(this._t('pr_title_n', { n: p.sources }))} ${esc(this._t('pr_overlaps_n', { n: p.overlaps }))} ${esc(this._t('pr_schools_n', { n: p.schools }))} ${esc(this._t('pr_concepts_n', { n: p.concepts }))}</span></div>`;
    }).join('') + `</div>`;
    return html;
  }

  // 🏛 Sources (mig 5160, owner 11/30: "we need federations, and then the confederations too … 1 pill that says fifa … all
  // possible sources organised"): FIFA → the confederations → the federations → clubs, then books, coaches, analyses —
  // each with what it gives the taxonomy (principle entries · formation names · style entries · game models).
  _sourcesHtml(esc) {
    const d = this.data, S = d.all_sources || [], B = d.bodies || [], F = d.federations || [];
    const views = [['world', B.filter(b => b.kind === 'world').length], ['confederation', B.filter(b => b.kind === 'confederation').length],
                   ['federation', F.length], ['club', S.filter(x => x.kind === 'club').length], ['book', S.filter(x => x.kind === 'book').length],
                   ['coach', S.filter(x => x.kind === 'coach').length], ['analysis', S.filter(x => x.kind === 'analysis').length],
                   ['fh', S.filter(x => x.kind === 'fh').length]];
    if (!this.srcView) this.srcView = 'world';
    let html = `<div class="tx-dim" style="font-size:0.85rem; max-width:80ch; margin-bottom:6px;">${esc(this._t('src_lead'))}</div><div class="tx-pills sub">`
      + views.map(([k, n]) => `<button type="button" class="tx-pill ${this.srcView === k ? 'on' : ''}" data-tx="srcview" data-v="${k}">${esc(this._t('src_k_' + k))}<span class="n">${n}</span></button>`).join('') + `</div>`;
    const gives = (x) => (x.p || x.f || x.s || x.m) ? this._t('src_gives', { p: x.p, f: x.f, s: x.s, m: x.m }) : this._t('src_gives_none');
    const srcRow = (x) => `<li>${x.url ? `<a class="tx-link" href="${esc(x.url)}" target="_blank" rel="noopener">${esc(x.title)}</a>` : esc(x.title)} <span class="tx-dim" style="font-size:0.8rem;">— ${esc(gives(x))}</span></li>`;
    const bodyRow = (b) => {
      const src = b.source_id != null && S.find(x => x.id === b.source_id);
      return `<div class="df-box" style="margin:6px 0;"><div class="df-word">${esc(b.name)}</div>
        <div class="tx-dim">${esc(b.region || '')}${b.kind === 'confederation' ? ' · ' + esc(this._t('src_feds_n', { n: b.federations })) : ''}</div>
        <div><span class="df-badge ${b.status === 'found' || b.status === 'known' ? 'on' : b.status === 'partial' ? 'off' : 'none'}">${esc(this._t('fed_' + b.status))}</span>
          ${b.url ? ` <a class="tx-link" href="${esc(b.url)}" target="_blank" rel="noopener">${esc(this._t('src_open'))}</a>` : ''}</div>
        ${b.note ? `<div class="tx-dim" style="font-size:0.85rem;">${esc(b.note)}</div>` : ''}${src ? `<ul class="tx-list">${srcRow(src)}</ul>` : ''}</div>`;
    };
    if (this.srcView === 'world') return html + B.filter(b => b.kind === 'world').map(bodyRow).join('')
      + `<div class="tx-h">${esc(this._t('src_fifa_docs'))}</div><ul class="tx-list">${S.filter(x => /^FIFA/i.test(x.title)).map(srcRow).join('')}</ul>`;
    if (this.srcView === 'confederation') return html + B.filter(b => b.kind === 'confederation').map(bodyRow).join('');
    if (this.srcView === 'federation') return html + this._federationsHtml(esc);
    return html + `<ul class="tx-list">${S.filter(x => x.kind === this.srcView).sort((a, b) => (b.p + b.f + b.s + b.m) - (a.p + a.f + a.s + a.m)).map(srcRow).join('')}</ul>`;
  }
  // 📜 Principles → 🏛 Sources (owner 11/30: "principles doesn't get its own source pill inside it?"): only the sources that
  // feed principles, by kind, each with how many entries it gives and the common principles they land on.
  _topicSourcesHtml(esc) {
    const d = this.data, S = (d.all_sources || []).filter(x => x.p > 0), E = d.principle_entries || [];
    const P = new Map((d.play_principles || []).map(p => [p.id, p]));
    const kinds = ['federation', 'club', 'book', 'coach', 'analysis', 'fh'].filter(k => S.some(x => x.kind === k));
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:0 0 6px; max-width:75ch;">${esc(this._t('pr_src_lead', { n: S.length, e: E.length }))}</div>`;
    for (const k of kinds) {
      const list = S.filter(x => x.kind === k).sort((a, b) => b.p - a.p);
      html += `<div class="tx-h">${esc(this._t('src_k_' + k))} <span class="tx-dim">${list.length}</span></div><ul class="tx-list">`;
      for (const x of list) {
        const ids = [...new Set(E.filter(e => e.source_id === x.id && e.principle_id != null).map(e => e.principle_id))];
        const chips = ids.map(id => P.get(id)).filter(Boolean).map(p => `<button type="button" class="df-vs tx-link" data-tx-open="principle" data-k="${esc(p.code)}">${esc(p.title)}</button>`).join(' ');
        html += `<li>${x.url ? `<a class="tx-link" href="${esc(x.url)}" target="_blank" rel="noopener">${esc(x.title)}</a>` : esc(x.title)} <span class="tx-dim" style="font-size:0.8rem;">— ${esc(this._t('pr_src_n', { n: x.p }))}</span><div>${chips}</div></li>`;
      }
      html += `</ul>`;
    }
    return html;
  }
  _federationsHtml(esc) {
    const feds = this.data.federations || [], srcs = new Map((this.data.sources || []).map(s => [s.id, s]));
    const confs = [...new Set(feds.map(f => f.confederation))];
    const statuses = ['found', 'known', 'partial', 'not_published', 'not_searched'];   // + partial (11/30 sweep)
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('fed_intro'))}</div>`;
    for (const c of confs) {
      const mine = feds.filter(f => f.confederation === c);
      html += `<div class="tx-moment">${esc(c)} <span class="tx-dim" style="font-size:0.8rem;">${statuses.map(st => esc(this._t('fed_' + st)) + ' ' + mine.filter(f => f.status === st).length).join(' · ')}</span></div>`;
      for (const st of statuses) {
        const list = mine.filter(f => f.status === st);
        if (!list.length) continue;
        html += `<div class="tx-principle">${esc(this._t('fed_' + st))}</div><ul class="tx-list">` + list.map(f => {
          const s = f.source_id != null ? srcs.get(f.source_id) : null;
          const name = f.url ? `<a class="tx-link" href="${esc(f.url)}" target="_blank" rel="noopener">${esc(f.name)}</a>` : esc(f.name);
          return `<li>${name}${s ? ` <span class="tx-dim">— ${esc(s.title)}</span>` : ''}${f.note ? ` <span class="tx-dim">· ${esc(f.note)}</span>` : ''}${f.searched ? `<div class="tx-dim" style="font-size:0.75rem;">🔍 ${esc(this._t('fed_searched'))}: ${esc(f.searched)}</div>` : ''}</li>`;
        }).join('') + `</ul>`;
      }
    }
    return html;
  }

  _principleSheet(code, esc) {
    const d = this.data, p = (d.play_principles || []).find(x => x.code === code);
    if (!p) return '';
    const srcs = new Map((d.sources || []).map(s => [s.id, s]));
    const kids = (d.play_principles || []).filter(x => x.parent_id === p.id);
    const parent = p.parent_id != null ? (d.play_principles || []).find(x => x.id === p.parent_id) : null;
    const entries = (d.principle_entries || []).filter(e => e.principle_id === p.id || kids.some(k => k.id === e.principle_id));
    const rel = ['same', 'part_of', 'overlaps'];
    // other names = the aka + every source's own wording linked as the SAME principle, de-duplicated (was on the card)
    const seen = new Set([p.title.toLowerCase()]), names = [];
    for (const t of [...(p.aka ? p.aka.split(/[;,·]\s*/) : []), ...entries.filter(e => e.principle_id === p.id && e.relation === 'same').map(e => e.term)]) {
      const k = t.trim().toLowerCase(); if (k && !seen.has(k)) { seen.add(k); names.push(t.trim()); } }
    // 12/03: "x concepts linked", and of those how many the engine has built (concept status wired) — not the count of tagged
    // code spots (game_engine_behaviours), which read as concepts and confused the owner
    const cix0 = this._index().concept, linked = (p.concepts_by || []).map(x => cix0.get(x.c)).filter(Boolean);
    const wired = linked.filter(c => c.status === 'wired').length;
    let html = `<h3 style="margin:6px 0 2px;">${esc(p.title)}</h3>
      <div class="tx-meta">${esc(this._t('pr_meta', { s: p.sources, o: p.overlaps, k: p.schools, l: this._t('pl_' + p.level), side: this._t('side_' + p.side) }))} · ${esc(p.decided_by)}</div>`
      + this._kv([[this._t('pr_l_names'), names.join(' · ')], [this._t('pr_def'), p.definition], [this._t('pr_not'), p.is_not],
                  [this._t('pr_parent'), parent ? `<button type="button" class="tx-link" data-tx-open="principle" data-k="${esc(parent.code)}">${esc(parent.title)}</button>` : '', true],
                  [this._t('pr_kids'), kids.map(k => `<button type="button" class="tx-link" data-tx-open="principle" data-k="${esc(k.code)}">${esc(k.title)}</button>`).join(', '), true],
                  [this._t('pr_chain'), this._t('pr_concepts_built', { c: linked.length, w: wired, q: linked.length - wired })],
                  [this._t('tab_models'), (d.game_models || []).filter(m => (m.principles || []).some(x => x.principle_id === p.id))
                     .map(m => `<button type="button" class="tx-link" data-tx-open="model" data-k="${m.id}">${esc(m.name)}</button>`).join(', '), true],
                  [this._t('pr_note'), p.note]], esc);
    // 🔗 The concepts that carry it out (game_concept_principles, mig 5309): ways of doing it, then what helps.
    const cix = this._index().concept;
    for (const r of ['way_of', 'supports']) {
      const list = (p.concepts_by || []).filter(x => x.r === r).map(x => cix.get(x.c)).filter(Boolean);
      html += `<div class="tx-h">${esc(this._t('pr_impl_' + r))} <span class="tx-dim">${list.length}</span></div>`
        + (list.length ? `<ul class="tx-list">${list.map(c => `<li>${this._conceptLink(c, esc)} <span class="tx-dim">· ${esc(this._t(c.status === 'wired' ? 'pr_tag_built' : 'pr_tag_not_built'))}</span></li>`).join('')}</ul>`
                       : `<div class="tx-dim">${esc(this._t('pr_impl_none'))}</div>`);
    }
    if (window.MainMenu && MainMenu._access && MainMenu._access.admin) {   // the server checks too (admins only)
      html += `<div class="tx-pills">${['adopt', 'reject', ''].map(v => `<button type="button" class="tx-pill ${(p.verdict || '') === v ? 'on' : ''}" data-tx="verdict" data-code="${esc(p.code)}" data-v="${v}">${esc(this._t('pr_set_' + (v || 'pop')))}</button>`).join('')}</div>`;
    }
    for (const r of rel) {
      const list = entries.filter(e => e.relation === r);
      if (!list.length) continue;
      html += `<div class="tx-h">${esc(this._t('pr_rel_' + r))} <span class="tx-dim">${new Set(list.map(e => e.source_id)).size}</span></div><ul class="tx-list">` + list.map(e => {
        const s = srcs.get(e.source_id) || {};
        const t = s.url ? `<a class="tx-link" href="${esc(s.url)}" target="_blank" rel="noopener">${esc(s.title || s.code)}</a>` : esc(s.title || s.code);
        return `<li><strong>${esc(e.term)}</strong> <span class="tx-dim">(${esc(e.lang)})</span> — ${t}${s.school ? ` <span class="tx-dim">· ${esc(this._t('pr_school', { s: s.school }))}</span>` : ''}${e.verified ? '' : ` <span class="tx-dim">· ${esc(this._t('pr_unverified'))}</span>`}</li>`;
      }).join('') + `</ul>`;
    }
    return html;
  }

  // ── shared: a source's name for something, with its link and school ──────────────────────────────────────
  _srcLine(sourceId, words, extra, esc) {
    const s = (this.data.sources || []).find(x => x.id === sourceId) || {};
    const t = s.url ? `<a class="tx-link" href="${esc(s.url)}" target="_blank" rel="noopener">${esc(s.title || s.code)}</a>` : esc(s.title || s.code || '');
    return `<li><strong>${esc(words)}</strong>${extra ? ` <span class="tx-dim">${esc(extra)}</span>` : ''} — ${t}${s.school ? ` <span class="tx-dim">· ${esc(this._t('pr_school', { s: s.school }))}</span>` : ''}</li>`;
  }
  _byRelation(entries, line, esc) {
    let html = '';
    for (const r of ['same', 'part_of', 'overlaps']) {
      const list = entries.filter(e => (e.relation || 'same') === r);
      if (!list.length) continue;
      html += `<div class="tx-h">${esc(this._t('pr_rel_' + r))} <span class="tx-dim">${new Set(list.map(e => e.source_id)).size}</span></div><ul class="tx-list">${list.map(line).join('')}</ul>`;
    }
    return html;
  }

  // ── 🧩 Formations (mig 1938): named systems, by sources then real starts ──────────────────────────────────
  _formationsHtml(esc) {
    const fams = this.data.formation_families || [];
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('fm_intro'))}</div>`;
    for (const ph of ['base', 'in_possession', 'historic']) {
      const list = fams.filter(f => f.phase === ph);
      if (!list.length) continue;
      html += `<div class="tx-moment">${esc(this._t('fm_ph_' + ph))}</div><div class="tx-grid">` + list.map(f => {
        const par = f.parent_id != null ? fams.find(x => x.id === f.parent_id) : null;
        return `<div class="tx-card" data-reach="${f.boards ? 'played' : f.sources >= 2 ? 'job' : 'named'}" data-tx-open="family" data-k="${f.id}">
          <div class="tx-title">${esc(f.title)}${f.title !== f.code ? ` <span class="tx-dim">${esc(f.code)}</span>` : ''}</div>
          <div class="tx-meta">${esc(this._t('fm_meta', { s: f.sources, u: f.uses, b: f.boards, t: f.sim_teams }))}</div>
          ${par ? `<div class="tx-line tx-dim">${esc(this._t('fm_variant', { p: par.title }))}</div>` : ''}</div>`;
      }).join('') + `</div>`;
    }
    return html;
  }
  _familySheet(id, esc) {
    const d = this.data, f = (d.formation_families || []).find(x => x.id === id);
    if (!f) return '';
    const kids = (d.formation_families || []).filter(x => x.parent_id === id), par = (d.formation_families || []).find(x => x.id === f.parent_id);
    const boards = (d.boards || []).filter(b => b.family_id === id);
    const models = (d.game_models || []).filter(m => m.family_id === id);
    const link = (x) => `<button type="button" class="tx-link" data-tx-open="family" data-k="${x.id}">${esc(x.title)}</button>`;
    let html = `<h3 style="margin:6px 0 2px;">${esc(f.title)}</h3><div class="tx-meta">${esc(this._t('fm_meta', { s: f.sources, u: f.uses, b: f.boards, t: f.sim_teams }))} · ${esc(f.decided_by)}</div>`
      + this._kv([[this._t('pr_aka'), f.aka], [this._t('pr_def'), f.definition], [this._t('pr_parent'), par ? link(par) : '', true],
                  [this._t('pr_kids'), kids.map(link).join(', '), true], [this._t('fm_boards'), boards.map(b => esc(b.name)).join(' · '), true],
                  [this._t('tab_models'), models.map(m => `<button type="button" class="tx-link" data-tx-open="model" data-k="${m.id}">${esc(m.name)}</button>`).join(', '), true]], esc);
    return html + this._byRelation((d.formation_entries || []).filter(e => e.family_id === id),
      e => this._srcLine(e.source_id, e.name, [e.context, e.uses != null ? this._t('fm_uses', { n: e.uses }) : ''].filter(Boolean).join(' · '), esc), esc);
  }

  // ── 🎨 Playing styles (mig 1939): the axes, then the named styles with their profile ──────────────────────
  _profileHtml(profile, esc) {
    const dims = new Map((this.data.style_dimensions || []).map(x => [x.id, x]));
    return (profile || []).filter(p => p.value).map(p => { const x = dims.get(p.dimension_id); return x ? `<span class="tx-chip on" title="${esc(x.title)}">${esc(p.value > 0 ? x.high : x.low)}${Math.abs(p.value) > 1 ? ' ●●' : ' ●'}</span>` : ''; }).join(' ');
  }
  _stylesHtml(esc) {
    const d = this.data, ms = new Map((d.moments || []).map(m => [m.code, m.title]));
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('st_intro'))}</div>`;
    html += `<div class="tx-moment">${esc(this._t('st_named'))}</div><div class="tx-grid">` + (d.styles || []).map(st => `
      <div class="tx-card" data-reach="${st.sources >= 2 ? 'played' : 'named'}" data-tx-open="style" data-k="${st.id}">
        <div class="tx-title">${esc(st.title)} ${st.era ? `<span class="tx-dim">${esc(st.era)}</span>` : ''}</div>
        <div class="tx-meta">${esc(this._t('st_meta', { s: st.sources }))}${st.aka ? ' · ' + esc(st.aka) : ''}</div>
        <div class="tx-line">${this._profileHtml(st.profile, esc)}</div></div>`).join('') + `</div>`;
    html += `<div class="tx-moment">${esc(this._t('st_axes'))}</div><ul class="tx-list">` + (d.style_dimensions || []).map(x =>
      `<li><strong>${esc(x.title)}</strong> <span class="tx-dim">(${esc(ms.get(x.moment) || x.moment)})</span>: ${esc(x.low)} ↔ ${esc(x.high)} — ${esc(x.definition)} <span class="tx-dim">· ${esc(this._t('st_axis_meta', { s: x.sources, n: x.named, m: x.measure }))}</span></li>`).join('') + `</ul>`;
    return html;
  }
  _styleSheet(id, esc) {
    const d = this.data, st = (d.styles || []).find(x => x.id === id);
    if (!st) return '';
    const par = (d.styles || []).find(x => x.id === st.parent_id), kids = (d.styles || []).filter(x => x.parent_id === id);
    const link = (x) => `<button type="button" class="tx-link" data-tx-open="style" data-k="${x.id}">${esc(x.title)}</button>`;
    const models = (d.game_models || []).filter(m => m.style_id === id);
    let html = `<h3 style="margin:6px 0 2px;">${esc(st.title)}</h3><div class="tx-meta">${esc(this._t('st_meta', { s: st.sources }))}${st.era ? ' · ' + esc(st.era) : ''}</div>`
      + this._kv([[this._t('pr_aka'), st.aka], [this._t('pr_def'), st.definition], [this._t('st_profile'), this._profileHtml(st.profile, esc), true],
                  [this._t('pr_parent'), par ? link(par) : '', true], [this._t('pr_kids'), kids.map(link).join(', '), true],
                  [this._t('tab_models'), models.map(m => `<button type="button" class="tx-link" data-tx-open="model" data-k="${m.id}">${esc(m.name)}</button>`).join(', '), true]], esc);
    return html + this._byRelation((d.style_entries || []).filter(e => e.style_id === id), e => this._srcLine(e.source_id, e.name, e.context, esc), esc);
  }

  // ── 🗺 Game models (mig 1940): ours with everyone else's ───────────────────────────────────────────────────
  _modelsHtml(esc) {
    const d = this.data, sty = new Map((d.styles || []).map(x => [x.id, x])), fam = new Map((d.formation_families || []).map(x => [x.id, x]));
    let html = `<div class="tx-dim" style="font-size:0.82rem; margin:8px 0; max-width:75ch;">${esc(this._t('gm_intro'))}</div>`;
    for (const k of ['club', 'team', 'federation', 'school']) {
      const list = (d.game_models || []).filter(m => m.kind === k);
      if (!list.length) continue;
      html += `<div class="tx-moment">${esc(this._t('gm_kind_' + k))}</div><div class="tx-grid">` + list.map(m => `
        <div class="tx-card" data-reach="${(m.moments || []).length ? 'played' : 'named'}" data-tx-open="model" data-k="${m.id}">
          <div class="tx-title">${esc(m.name)} ${m.era ? `<span class="tx-dim">${esc(m.era)}</span>` : ''}</div>
          <div class="tx-meta">${[m.style_id ? sty.get(m.style_id)?.title : '', m.family_id ? fam.get(m.family_id)?.title : ''].filter(Boolean).map(esc).join(' · ') || esc(this._t('gm_no_style'))}</div>
          <div class="tx-cue tx-dim">${esc(m.note)}</div>${this._modelChoicesHtml(m, esc)}</div>`).join('') + `</div>`;
    }
    return html;
  }
  // 12/01 owner: models don't write the universal principles down ("superfluous" "yet important") — every model INHERITS
  // every fundamental principle; only its choices show: puts first (emphasis ≥ 1, own words = how) / gives up (emphasis 0).
  _modelChoices(m) {
    const pp = new Map((this.data.play_principles || []).map(x => [x.id, x])), best = new Map();
    for (const x of m.principles || []) { const p = pp.get(x.principle_id); if (!p) continue;
      const b = best.get(p.id); if (!b || x.emphasis > b.emphasis || (!b.words && x.words)) best.set(p.id, { p, emphasis: x.emphasis, words: x.words || (b && b.words) || '' }); }
    const all = [...best.values()], fund = (this.data.play_principles || []).filter(p => p.level === 'fundamental');
    return { fund, first: all.filter(c => c.emphasis > 0 && c.p.level === 'fundamental'), also: all.filter(c => c.emphasis > 0 && c.p.level !== 'fundamental'),
             gives: all.filter(c => c.emphasis === 0), byId: best };
  }
  _modelChoicesHtml(m, esc) {
    const c = this._modelChoices(m), names = (l) => l.map(x => esc(x.p.title)).join(', ');
    const line = (tier, l, col) => l.length ? `<div class="tx-line"${col ? ` style="color:${col};"` : ''}><b>${esc(this._t(tier))}:</b> ${names(l)}</div>` : '';
    return `<div class="tx-line tx-dim">${esc(this._t('gm_inherits', { n: c.fund.length }))}</div>`
      + (c.first.length || c.also.length || c.gives.length
          ? line('gm_first', c.first) + line('gm_also', c.also) + line('gm_gives_up', c.gives, '#f43f5e')
          : `<div class="tx-line tx-dim">${esc(this._t('gm_unmapped'))}</div>`);
  }
  _modelUniversalHtml(m, esc) {
    const c = this._modelChoices(m);
    const chip = (p) => { const x = c.byId.get(p.id), st = !x ? 'inh' : x.emphasis === 0 ? 'gives' : 'first';
      const style = st === 'first' ? 'border-color:#22c55e; background:rgba(34,197,94,0.15);' : st === 'gives' ? 'border-color:#f43f5e; background:rgba(244,63,94,0.15);' : 'opacity:0.45;';
      return `<button type="button" class="tx-chip" style="${style}" data-tx-open="principle" data-k="${esc(p.code)}" title="${esc(x && x.words ? '“' + x.words + '”' : p.title)}">${esc(p.title)}</button>`; };
    const side = (sd) => { const l = c.fund.filter(p => p.side === sd); return l.length ? `<div class="tx-line"><b>${esc(this._t('gm_side_' + sd))}:</b> <span style="display:inline-flex; flex-wrap:wrap; gap:4px;">${l.map(chip).join('')}</span></div>` : ''; };
    return `<div class="tx-h">${esc(this._t('gm_univ_h'))}</div>${side('attack')}${side('defend')}<div class="tx-dim" style="font-size:0.76rem; margin-top:4px;">${esc(this._t('gm_univ_note'))}</div>`
      + `<div class="tx-h">${esc(this._t('gm_own_h'))}</div>`;
  }
  _modelSheet(id, esc) {
    const d = this.data, m = (d.game_models || []).find(x => x.id === id);
    if (!m) return '';
    const sty = (d.styles || []).find(x => x.id === m.style_id), fam = (d.formation_families || []).find(x => x.id === m.family_id);
    const src = (d.sources || []).find(x => x.id === m.source_id), pp = new Map((d.play_principles || []).map(x => [x.id, x]));
    let html = `<h3 style="margin:6px 0 2px;">${esc(m.name)}</h3><div class="tx-meta">${esc(this._t('gm_kind_' + m.kind))}${m.era ? ' · ' + esc(m.era) : ''}${m.verified ? '' : ' · ' + esc(this._t('pr_unverified'))}</div>`
      + this._kv([[this._t('gm_whose'), src ? (src.url ? `<a class="tx-link" href="${esc(src.url)}" target="_blank" rel="noopener">${esc(src.title)}</a>` : esc(src.title)) : '', true],
                  [this._t('pr_def'), m.note],
                  [this._t('tab_styles'), sty ? `<button type="button" class="tx-link" data-tx-open="style" data-k="${sty.id}">${esc(sty.title)}</button>` : '', true],
                  [this._t('tab_formations'), fam ? `<button type="button" class="tx-link" data-tx-open="family" data-k="${fam.id}">${esc(fam.title)}</button>` : '', true],
                  [this._t('st_profile'), this._profileHtml(m.settings, esc), true],
                  [this._t('gm_concepts'), m.concepts ? String(m.concepts) : '']], esc);
    html += this._modelUniversalHtml(m, esc);
    for (const mo of d.moments || []) {
      const plan = (m.moments || []).find(x => x.moment === mo.code), prs = (m.principles || []).filter(x => x.moment === mo.code);
      if (!plan && !prs.length) continue;
      html += `<div class="tx-h">${esc(mo.title)}</div>${plan ? `<div class="tx-cue">${esc(plan.plan)}</div>` : ''}`
        + (prs.length ? `<ul class="tx-list">${prs.map(x => { const p = pp.get(x.principle_id); return `<li${x.emphasis === 0 ? ' style="color:#f43f5e;"' : ''}>${x.emphasis === 0 ? esc(this._t('gm_gives_up')) + ': ' : ''}${p ? `<button type="button" class="tx-link" data-tx-open="principle" data-k="${esc(p.code)}">${esc(p.title)}</button>` : ''}${x.words ? ` <span class="tx-dim">— “${esc(x.words)}”</span>` : ''}</li>`; }).join('')}</ul>` : '');
    }
    return html;
  }

  async _verdict(code, verdict) {
    try {
      const res = await this.auth.fetch(`/api/tactic-plans/taxonomy/principles/${encodeURIComponent(code)}/verdict`,
        { method: 'PUT', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ verdict, note: '' }) });
      if (!res.ok) throw new Error('HTTP ' + res.status);
      await this._load();
      this._render();
      this._renderDetail();
    } catch (_) { /* the sheet stays as it was */ }
  }

  // ── 🦶 Techniques: the tree as nested lists ────────────────────────────
  // 🦶 Techniques — every action a player can do (owner 11/30: "every action a player can do needs a rating"), the tree with,
  // per node: the REAL numbers (mig 5149, StatsBomb PL 2015/16 — on the node the source tells apart; children inherit) and
  // what the ENGINE does with it (✅ yes / 🟡 partial / ⛔ no → its C++). Tap a technique for its sheet.
  _techniquesHtml(esc) {
    const T = this.data.techniques || [], byId = new Map(T.map(t => [t.id, t])), kids = new Map();
    for (const t of T) { const k = t.parent_id == null ? 0 : t.parent_id; if (!kids.has(k)) kids.set(k, []); kids.get(k).push(t); }
    const tech = T.filter(t => t.node === 'technique');
    const eng = (s) => tech.filter(t => t.engine && t.engine.status === s).length;
    const lead = this._t('tq_lead', { n: tech.length, real: T.filter(t => t.real).length, yes: eng('yes'), part: eng('partial'), no: eng('no'),
                                     unchecked: tech.filter(t => !t.engine).length });
    const badge = (t) => t.engine ? `<span class="df-badge ${t.engine.status === 'yes' ? 'on' : t.engine.status === 'partial' ? 'off' : 'none'}">${esc(this._t('tq_engine_' + t.engine.status))}</span>` : '';
    // R2: OUR engine's count beside the real one — green near it, amber off it (×⅔ … ×1.5), red never; ✱ = not cut the same way yet
    const ours = (t) => {
      if (!t.ours || !t.real) return '';
      const r = t.real.per_match ? t.ours.per_match / t.real.per_match : 0;
      const col = !t.ours.per_match ? '#f43f5e' : r < 0.67 || r > 1.5 ? '#f59e0b' : '#22c55e';
      return ` <span class="df-vs" style="border-color:${col}; color:${col};" title="${esc(t.ours.note || '')}">${esc(this._t('tq_ours', { m: t.ours.per_match }))}${t.ours.note ? ' ✱' : ''}</span>`;
    };
    const real = (t) => {
      if (t.real) return ` <span class="df-vs">${esc(this._t('tq_real', { m: t.real.per_match, s: t.real.success != null ? t.real.success + '%' : '—' }))}</span>` + ours(t);
      for (let p = byId.get(t.parent_id); p; p = byId.get(p.parent_id)) if (p.real) return ` <span class="tx-dim" style="font-size:0.75rem;">${esc(this._t('tq_inherits', { from: p.title }))}</span>`;
      return '';
    };
    const tree = (parent, depth) => {
      const list = kids.get(parent) || [];
      if (!list.length) return '';
      return `<ul class="tx-list">${list.map(t => `<li><button type="button" class="tx-link" data-tx-open="technique" data-k="${t.id}">${depth === 0 ? `<strong>${esc(t.title)}</strong>` : esc(t.title)}</button>${real(t)} ${badge(t)}${t.how && t.node === 'technique' ? ` <span class="tx-dim">— ${esc(t.how)}</span>` : ''}${tree(t.id, depth + 1)}</li>`).join('')}</ul>`;
    };
    return `<div class="tx-dim" style="font-size:0.85rem; max-width:80ch; margin-bottom:6px;">${esc(lead)}</div>` + tree(0, 0);
  }
  _techniqueSheet(id, esc) {
    const T = this.data.techniques || [], byId = new Map(T.map(t => [t.id, t])), t = byId.get(id);
    if (!t) return '';
    const chain = []; for (let p = byId.get(t.parent_id); p; p = byId.get(p.parent_id)) chain.unshift(p);
    let inh = null; if (!t.real) for (let p = byId.get(t.parent_id); p && !inh; p = byId.get(p.parent_id)) if (p.real) inh = p;
    const r = t.real || (inh && inh.real), e = t.engine;
    this._want = e && e.file ? { file: e.file, from: Math.max(1, (e.line || 1) - 6), to: (e.line || 1) + 44, hit: e.line || 0 } : null;
    const kids = T.filter(k => k.parent_id === t.id);
    return `<h3>${esc(t.title)}</h3><div class="tx-dim tx-code">game_techniques · ${esc(t.code)}</div>
      <div class="tx-dim">${chain.map(p => `<button type="button" class="tx-link" data-tx-open="technique" data-k="${p.id}">${esc(p.title)}</button>`).join(' → ')}</div>
      ${t.how ? `<p>${esc(t.how)}</p>` : ''}
      <h4>${esc(this._t('tq_h_real'))}</h4>` + (r ? this._kv([[this._t('tq_f_per_match'), String(r.per_match)], [this._t('tq_f_success'), r.success != null ? r.success + '%' : '—'],
        [this._t('tq_f_n'), String(r.n)], [this._t('tq_f_measure'), r.measure], [this._t('tq_f_source'), r.source],
        [this._t('tq_f_from'), inh ? this._t('tq_inherits', { from: inh.title }) : this._t('tq_own')]], esc) : `<p class="tx-dim">${esc(this._t('tq_no_real'))}</p>`)
      + (t.ours ? `<h4>${esc(this._t('tq_h_ours'))}</h4>` + this._kv([[this._t('tq_f_per_match'), String(t.ours.per_match)], [this._t('tq_f_success'), t.ours.success != null ? t.ours.success + '%' : null],
        [this._t('tq_f_matches'), String(t.ours.matches)], [this._t('tq_f_note'), t.ours.note]], esc) : '')
      + `<h4>${esc(this._t('tq_h_engine'))}</h4>` + (e ? this._kv([[this._t('tq_f_engine'), this._t('tq_engine_' + e.status)], [this._t('tq_f_how'), e.how],
        [this._t('tq_f_where'), e.file ? `${e.file}:${e.line || ''}` : null], [this._t('tq_f_checked'), e.checked]], esc) : `<p class="tx-dim">${esc(this._t('tq_no_engine'))}</p>`)
      + (kids.length ? `<h4>${esc(this._t('tq_h_kids'))}</h4><div>${kids.map(k => `<button type="button" class="tx-link" data-tx-open="technique" data-k="${k.id}">${esc(k.title)}</button>`).join(' · ')}</div>` : '')
      + (this._want ? `<h4>${esc(this._t('s_source'))}</h4><pre class="tx-src" data-tx-src>${esc(this._t('loading'))}</pre>` : '');
  }

  // ── 📏 Roles · measures · Laws · placement rules ──────────────────────
  // ⚖️ Each Law: its status in the engine, the numbers it sets (game_law_measures, mig 5370 — Law 1 is what core::Pitch
  // reads) and the judgements inside it (cue → call, who makes it).
  _lawsHtml(esc) {
    const badge = (on, txt) => `<span class="df-badge ${on === true ? 'on' : on === false ? 'none' : 'off'}">${esc(txt)}</span>`;
    const st = { wired: true, partial: null, teaching: false };
    const num = (v) => (+v).toString();
    return `<ul class="tx-list">${(this.data.laws || []).map(l => {
      const M = l.measures || [], J = l.judgements || [];
      return `<li><strong>${esc(l.number)}</strong> ${esc(l.title)} ${badge(st[l.status], this._t('law_status_' + l.status))}`
        + (l.summary ? ` <span class="tx-dim">— ${esc(l.summary)}</span>` : '')
        + (M.length ? `<div class="tx-h" style="margin-top:6px;">${esc(this._t('law_measures'))}</div><ul class="tx-list">${M.map(m =>
            `<li><strong>${esc(m.title)}</strong> ${m.value != null ? `${esc(num(m.value))} ${esc(m.unit)} ` : ''}${badge(m.in_engine, this._t(m.in_engine ? 'law_in_engine' : 'law_dictionary'))}`
            + (m.min != null || m.max != null ? ` <span class="tx-dim">${esc(this._t('law_range'))} ${esc(m.min != null ? num(m.min) : '…')}–${esc(m.max != null ? num(m.max) : '…')} ${esc(m.unit)}</span>` : '')
            + `<div class="tx-dim" style="font-size:0.8rem;">${esc(m.what)}</div></li>`).join('')}</ul>` : '')
        + (J.length ? `<div class="tx-h" style="margin-top:6px;">${esc(this._t('law_judgements'))}</div><ul class="tx-list">${J.map(j =>
            `<li><strong>${esc(j.title)}</strong> ${badge(j.status === 'wired', this._t('law_status_' + (j.status === 'wired' ? 'wired' : 'teaching')))}`
            + ` <span class="tx-dim">— ${esc(this._t('law_by_' + j.made_by))}</span><div class="tx-dim" style="font-size:0.8rem;">${esc(j.cue_call)}</div></li>`).join('')}</ul>` : '')
        + `</li>`;
    }).join('')}</ul>`;
  }
  _rolesHtml(esc) {
    const d = this.data, list = (rows, f) => `<ul class="tx-list">${(rows || []).map(r => `<li>${f(r)}</li>`).join('')}</ul>`;
    return list(d.roles, r => esc(r.title)) + `<div class="tx-h">${esc(this._t('h_rules'))}</div>` + list(d.rules, r => esc(r.label));
  }
  _measuresHtml(esc) {
    return `<ul class="tx-list">${(this.data.measures || []).map(r => `<li>${esc(r.title)}</li>`).join('')}</ul>`;
  }
  // 🦶 Skills → Ratings (11/30 owner: "way more ratings … all ratings need to also work in engine"): every rating a player
  // has today, by family, with what it does in the engine (✅ drives it / ⛔ not yet) and the engine numbers it moves
  // (game_rating_effects). From R3 each technique gets its own rating here too.
  _ratingsHtml(esc) {
    const A = this.data.attributes || [];
    // three honest states (11/30): ✅ live — a game_rating_effects row with a fitted strength; 🟡 plumbed, strength 0 (not fitted
    // to the real between-player spread yet); ⛔ not in the engine
    const state = (a) => (a.live || []).length ? 'live' : (a.effects || []).length ? 'zero' : 'no';
    const live = A.filter(a => state(a) === 'live').length, zero = A.filter(a => state(a) === 'zero').length;
    let html = `<div class="tx-dim" style="font-size:0.85rem; max-width:80ch; margin-bottom:6px;">${esc(this._t('rt_lead', { n: A.length, w: live, z: zero }))}</div>`;
    for (const cat of [...new Set(A.map(a => a.category))]) {
      html += `<div class="tx-h">${esc(this._t('rt_cat_' + cat) || cat)}</div><ul class="tx-list">`;
      for (const a of A.filter(x => x.category === cat)) {
        const st = state(a), on = st !== 'no';
        html += `<li><strong>${esc(a.name)}</strong> <span class="df-badge ${st === 'live' ? 'on' : st === 'zero' ? 'off' : 'none'}">${esc(this._t(st === 'live' ? 'rt_engine_yes' : st === 'zero' ? 'rt_engine_zero' : 'rt_engine_no'))}</span> <span class="tx-dim">— ${esc(a.description)}</span>`
          + `<div class="tx-dim" style="font-size:0.8rem;">${esc(a.scales)}${on ? ' · ' + esc(this._t('rt_moves', { f: a.effects.join(', ') })) : ''}</div></li>`;
      }
      html += `</ul>`;
    }
    return html;
  }


  // ── ⚙️ Engine: every behaviour it has, its classes, its vocabulary ──────
  _engineHtml(esc) {
    const d = this.data, ix = this._index(), all = d.behaviours || [];
    const sets = { all, concept: all.filter(b => b.status === 'concept'), unnamed: all.filter(b => b.status === 'unnamed'),
                   fudge: all.filter(b => b.status === 'fudge'), read: all.filter(b => b.read) };
    const pills = ['all', 'concept', 'unnamed', 'fudge', 'read']
      .map(k => `<button type="button" class="tx-pill ${this.engine === k ? 'on' : ''}" data-tx="engine" data-v="${k}">${['concept', 'unnamed', 'fudge'].includes(k) ? `<span class="tx-dot" data-reach="${k}"></span>` : ''}${esc(this._t('beh_' + k))}<span class="n">${sets[k].length}</span></button>`).join('')
      + `<button type="button" class="tx-pill ${this.engine === 'classes' ? 'on' : ''}" data-tx="engine" data-v="classes">${esc(this._t('beh_classes'))}<span class="n">${(d.classes || []).length}</span></button>`
      + `<button type="button" class="tx-pill ${this.engine === 'terms' ? 'on' : ''}" data-tx="engine" data-v="terms">${esc(this._t('beh_terms'))}</button>`;
    const used = new Set(sets.concept.map(b => b.concept_id)).size;
    let body = '';
    if (this.engine === 'classes') body = this._classTreeHtml(esc);
    else if (this.engine === 'terms') {
      const terms = d.engine || [];
      const sec = (kind) => {
        const rows = terms.filter(t => t.kind === kind);
        return rows.length ? `<div class="tx-h">${esc(this._t('h_' + kind))} <span class="tx-dim">${rows.length}</span></div>
          <ul class="tx-list">${rows.map(t => `<li>${esc(t.title)}${t.note ? ` <span class="tx-dim">— ${esc(t.note)}</span>` : ''}</li>`).join('')}</ul>` : '';
      };
      body = sec('phase') + sec('state') + sec('decision') + sec('role');
    } else {
      body = (sets[this.engine] || all).map(b => this._behaviourRow(b, esc)).join('');
    }
    return `<div class="tx-dim" style="font-size:0.85rem; max-width:75ch;">${esc(this._t('engine_intro2', { n: all.length, used, total: (d.concepts || []).length }))}</div>
      <div class="tx-pills">${pills}</div>${body}`;
  }

  _behaviourRow(b, esc) {
    const ix = this._index(), c = b.concept_id != null ? ix.concept.get(b.concept_id) : null;
    const name = c ? `<button type="button" class="tx-link" data-tx-open="concept" data-k="${c.id}">${esc(c.title)}</button>`
      : b.status === 'unnamed' ? `<span>${esc(this._t('beh_suggested', { name: b.suggested || '' }))}</span>` : `<span>${esc(this._t('beh_fudge'))}</span>`;
    return `<div class="tx-row" data-status="${esc(b.status)}" data-tx-open="behaviour" data-k="${esc(b.code)}">
      <div style="font-size:0.86rem;">${esc(b.what)}</div>
      <div class="tx-meta">${b.read ? esc(this._t('beh_is_read')) + ' · ' : ''}${name}${b.symbol ? ` · <span class="tx-code">${esc(b.symbol)}</span>` : ''}${b.tag ? ` · ${esc(b.tag)}` : ''}</div>
    </div>`;
  }

  _classTreeHtml(esc) {
    const ix = this._index();
    const link = (n) => `<button type="button" class="tx-link tx-code" data-tx-open="class" data-k="${esc(n)}">${esc(n)}</button>`;
    const node = (n) => {
      const kids = (ix.kids.get(n) || []).slice().sort(), nb = (ix.behIn.get(n) || []).length;
      return `<li>${link(n)}${nb ? ` <span class="tx-dim">· ${esc(this._t('n_behaviours', { n: nb }))}</span>` : ''}${kids.length ? `<ul class="tx-list">${kids.map(node).join('')}</ul>` : ''}</li>`;
    };
    const roots = [...ix.cls.values()].filter(k => !k.parent || !ix.cls.has(k.parent)).map(k => k.name).sort();
    const families = roots.filter(n => (ix.kids.get(n) || []).length), loners = roots.filter(n => !(ix.kids.get(n) || []).length);
    return `<div class="tx-h">${esc(this._t('h_families'))}</div><ul class="tx-list">${families.map(node).join('')}</ul>
      <div class="tx-h">${esc(this._t('h_loners'))}</div><ul class="tx-list" style="columns: 2 260px;">${loners.map(node).join('')}</ul>`;
  }

  // ── The sheet: a concept's database row, a behaviour, or a C++ class ───
  _renderDetail() {
    const host = this.find('#tx-detail');
    if (!host) return;
    if (!this.detail || !this.data) { host.innerHTML = ''; return; }
    const esc = (v) => this.escapeHtml(String(v == null ? '' : v));
    const { type, key } = this.detail;
    const inner = type === 'principle' ? this._principleSheet(key, esc) : type === 'family' ? this._familySheet(Number(key), esc)
      : type === 'style' ? this._styleSheet(Number(key), esc) : type === 'model' ? this._modelSheet(Number(key), esc) : type === 'concept' ? this._conceptSheet(Number(key), esc) : type === 'db' ? this._dbSheet(Number(key), esc)
      : type === 'game' ? this._gameSheet(Number(key), esc)
      : type === 'technique' ? this._techniqueSheet(Number(key), esc)
      : type === 'behaviour' ? this._behaviourSheet(key, esc) : this._classSheet(key, esc);
    // 12/03 owner: "when you click a principle a full page detailed popup"
    const full = type === 'principle';
    host.innerHTML = `<div class="tx-sheet-back" data-tx="close"></div><div class="tx-sheet${full ? ' full' : ''}" role="dialog"><div class="tx-sheet-in">
      <div class="tx-pills" style="margin-top:0;">${this.trail.length ? `<button type="button" class="tx-pill" data-tx="back">${esc(this._t('back'))}</button>` : ''}
        <button type="button" class="tx-pill" data-tx="close">${esc(this._t('close'))}</button></div>${inner}</div></div>`;
    if (type === 'db') this._loadDb(Number(key));
    else if (type === 'concept') this._loadBooks(Number(key));
    else if (!['concept', 'game', 'principle', 'family', 'style', 'model'].includes(type) && (type !== 'technique' || this._want)) this._loadSource();
    const at = this.detail.sec && host.querySelector(`[data-tx-sec="${this.detail.sec}"]`);
    if (at) at.scrollIntoView({ block: 'start' });
  }

  _kv(rows, esc) {
    return `<dl class="tx-kv">${rows.filter(r => r[1] != null && r[1] !== '').map(([k, v, raw]) => `<dt>${esc(k)}</dt><dd>${raw ? v : esc(v)}</dd>`).join('')}</dl>`;
  }
  _classLink(n, esc) {
    return this._index().cls.has(n) ? `<button type="button" class="tx-link tx-code" data-tx-open="class" data-k="${esc(n)}">${esc(n)}</button>` : `<span class="tx-code">${esc(n)}</span>`;
  }
  _conceptLink(c, esc) { return `<button type="button" class="tx-link" data-tx-open="concept" data-k="${c.id}">${esc(c.title)}</button>`; }

  _conceptSheet(id, esc) {
    const d = this.data, ix = this._index(), c = ix.concept.get(id);
    if (!c) return '';
    const moment = ((d.moments || []).find(m => m.code === c.moment) || {}).title || c.moment;
    const principle = ((d.principles || []).find(p => p.id === c.principle_id) || {}).title;
    const reach = this._reach(c);
    let html = `<h3>${esc(c.title)}</h3><div class="tx-dim tx-code">game_concepts · id ${c.id} · ${esc(c.name)}</div>
      ${this._whereHtml(c, esc)}
      <h4>${esc(this._t('s_row'))}</h4>` + this._kv([
        [this._t('f_reach'), this._t('reach_' + reach)], [this._t('f_moment'), moment], [this._t('f_principle'), principle],
        [this._t('f_play_principles'), ['way_of', 'supports'].map(r => {   // 🔗 mig 5309: the principles it carries out
          const ps = (d.play_principles || []).filter(p => (p.concepts_by || []).some(x => x.c === id && x.r === r));
          return ps.length ? `${esc(this._t('f_pp_' + r))}: ` + ps.map(p => `<button type="button" class="tx-link" data-tx-open="principle" data-k="${esc(p.code)}">${esc(p.title)}</button>`).join(', ') : '';
        }).filter(Boolean).join(' · '), true],
        [this._t('f_family'), this._t('family_' + c.family) || c.family], [this._t('f_kind'), this._t('kind_' + c.kind) || c.kind], [this._t('f_status'), c.status],
        [this._t('f_taught'), c.taught_from], [this._t('f_definition'), c.definition], [this._t('f_cue'), c.cue], [this._t('f_lacking'), c.lacking],
        [this._t('f_sources'), c.sources || null]], esc);
    const out = (d.links || []).filter(l => l.from === id), inn = (d.links || []).filter(l => l.to === id);
    if (out.length || inn.length) {
      html += `<h4>${esc(this._t('s_links'))}</h4><ul class="tx-list">`
        + out.map(l => ix.concept.get(l.to) ? `<li>${esc(this._t('link_' + l.kind.replace('-', '_')) || l.kind)} ${this._conceptLink(ix.concept.get(l.to), esc)}</li>` : '').join('')
        + inn.map(l => ix.concept.get(l.from) ? `<li>${esc(this._t('link_' + l.kind.replace('-', '_') + '_by') || l.kind)} ${this._conceptLink(ix.concept.get(l.from), esc)}</li>` : '').join('') + `</ul>`;
    }
    const jobs = (d.jobs || []).filter(j => j.concept_id === id);
    html += `<h4>${esc(this._t('s_jobs'))}</h4>` + (jobs.length ? `<ul class="tx-list">${jobs.map(j => {
      const rule = (d.rules || []).find(r => r.code === j.rule);
      const nums = [j.dist_m != null ? `${j.dist_m} m` : '', j.press_m != null ? `press ${j.press_m} m` : '', j.lane_t != null ? `lane ${j.lane_t}` : ''].filter(Boolean).join(' · ');
      return `<li><strong>${esc(j.label)}</strong> <span class="tx-dim tx-code">${esc(j.code)}</span><br>${esc(rule ? rule.label : j.rule)}${nums ? ` <span class="tx-dim">(${esc(nums)})</span>` : ''} — ${this._classLink(this._ruleClass(j.rule), esc)}</li>`;
    }).join('')}</ul>` : `<div class="tx-dim">${esc(this._t('none_jobs'))}</div>`);
    const behs = ix.behOf.get(id) || [];
    const classes = this._where(c).classes;
    if (classes.length) html += `<h4 data-tx-sec="classes">${esc(this._t('s_classes'))}</h4><ul class="tx-list">${classes.map(n => `<li>${this._classLink(n, esc)} <span class="tx-dim tx-code">${esc(ix.cls.get(n).file)}</span></li>`).join('')}</ul>`;
    html += `<h4 data-tx-sec="behaviours">${esc(this._t('s_behaviours'))}</h4>` + (behs.length ? behs.map(b => this._behaviourRow(b, esc)).join('') : `<div class="tx-dim">${esc(this._t('none_behaviours'))}</div>`);
    const also = (d.behaviours || []).filter(b => b.concept_id !== id && (b.other || '').split(/,\s*/).includes(c.name));
    if (also.length) html += `<h4>${esc(this._t('s_near'))}</h4>` + also.map(b => this._behaviourRow(b, esc)).join('');
    // 📚 The coaching-book patterns tagged with it (coaching_book_pattern_concepts) — loaded on open.
    html += `<h4 data-tx-sec="books">${esc(this._t('s_books', { n: c.books_any || 0 }))}</h4>`
      + (c.books_any ? `<div data-tx-books="${c.id}"><p class="tx-dim">${esc(this._t('loading'))}</p></div>` : `<div class="tx-dim">${esc(this._t('none_books'))}</div>`);
    return html;
  }

  // ── 🎮 the concept in the game: what the engine does with it, and a live demo ──
  _gameSheet(id, esc) {
    const c = this._index().concept.get(id);
    if (!c) return '';
    const w = this._where(c);
    let html = `<h3>${esc(this._t('game_title', { title: c.title }))}</h3>
      <div class="tx-dim tx-code">game_concepts · id ${c.id} · ${this._conceptLink({ id: c.id, title: this._t('db_to_concept') }, esc)}</div>
      ${c.cue ? `<div style="font-size:0.9rem; margin-top:8px;">${esc(c.cue)}</div>` : ''}`;
    if (!w.played) return html + `<p class="tx-dim">${esc(this._t('where_game_no'))}</p>`;
    html += `<h4>${esc(this._t('game_s_watch'))}</h4>
      <button type="button" class="tx-pill on" data-tx="watch" data-v="${c.id}" style="font-size:0.9rem; padding:8px 16px;">${esc(this._t('game_watch'))}</button>
      <div class="tx-dim" style="font-size:0.8rem; margin-top:6px; max-width:70ch;">${esc(this._t(c.act ? 'game_watch_note' : 'game_watch_unreported'))}</div>
      <h4>${esc(this._t('game_s_how'))}</h4>`;
    if (c.act_note) html += `<div style="font-size:0.86rem; margin-bottom:6px;">${esc(c.act_note)}</div>`;
    html += w.game.map(b => this._behaviourRow(b, esc)).join('');
    return html;
  }

  // The popup on the live match.  It needs its opener (the words), so no 'noopener'.
  _watch(id) {
    window.open(`/concept.html?concept=${id}`, 'fh-concept-clips', 'popup=yes,width=1280,height=800');
  }

  // ── 🗄 the concept as the database holds it ────────────────────────────
  _dbSheet(id, esc) {
    const c = this._index().concept.get(id);
    if (!c) return '';
    return `<h3>${esc(this._t('db_title', { title: c.title }))}</h3>
      <div class="tx-dim tx-code">game_concepts · id ${c.id} · ${this._conceptLink({ id: c.id, title: this._t('db_to_concept') }, esc)}</div>
      <div data-tx-db="${c.id}"><p class="tx-dim">${esc(this._t('loading'))}</p></div>`;
  }

  async _loadBooks(id) {
    const c = this._index().concept.get(id);
    if (!c || !c.books_any) return;
    if (!this.booksCache) this.booksCache = new Map();
    let list = this.booksCache.get(id);
    if (!list) {
      try {
        const res = await this.auth.fetch('/api/tactic-plans/taxonomy/books?concept=' + id);
        list = res.ok ? await res.json() : null;
      } catch (_) { list = null; }
      if (list) this.booksCache.set(id, list);
    }
    const host = this.find(`[data-tx-books="${id}"]`);
    if (!host) return;
    const esc = (v) => this.escapeHtml(String(v == null ? '' : v));
    if (!list) { host.innerHTML = `<p>${esc(this._t('failed'))}</p>`; return; }
    const byBook = new Map();
    for (const p of list) { if (!byBook.has(p.book)) byBook.set(p.book, []); byBook.get(p.book).push(p); }
    host.innerHTML = [...byBook].map(([book, ps]) => `<div class="tx-principle">${esc(book)} <span class="tx-dim">${ps.length}</span></div><ul class="tx-list">`
      + ps.map(p => `<li><strong>${esc(p.title)}</strong>${p.main ? '' : ` <span class="tx-chip off">${esc(this._t('book_also'))}</span>`}${p.fit === 'loose' ? ` <span class="tx-chip off">${esc(this._t('book_loose'))}</span>` : ''}
          <span class="tx-dim">${esc(this._t('book_pages', { from: p.from, to: p.to }))}${p.vs ? ' · vs ' + esc(p.vs) : ''}</span><br>${esc(p.situation)}${p.outcome ? ` <span class="tx-dim">→ ${esc(p.outcome)}</span>` : ''}</li>`).join('') + `</ul>`).join('');
  }

  async _loadDb(id) {
    if (!this.dbCache) this.dbCache = new Map();
    let db = this.dbCache.get(id);
    if (!db) {
      try {
        const res = await this.auth.fetch('/api/tactic-plans/taxonomy/db?concept=' + id);
        db = res.ok ? await res.json() : null;
      } catch (_) { db = null; }
      if (db) this.dbCache.set(id, db);
    }
    const host = this.find(`[data-tx-db="${id}"]`);
    if (!host) return;
    const esc = (v) => this.escapeHtml(String(v == null ? '' : v));
    host.innerHTML = db ? this._dbHtml(id, db, esc) : `<p>${esc(this._t('failed'))}</p>`;
  }

  // A cell: a key into game_concepts / the behaviour index / a class becomes a link.
  _dbCell(table, col, v, selfId, esc) {
    if (v == null) return '<span class="tx-dim">—</span>';
    const ix = this._index(), text = typeof v === 'object' ? JSON.stringify(v) : String(v);
    if (col.ref === 'game_concepts.id' && Number(v) !== selfId && ix.concept.has(Number(v))) return this._conceptLink(ix.concept.get(Number(v)), esc);
    if (table === 'game_engine_behaviours' && col.name === 'code' && ix.beh.has(text)) return `<button type="button" class="tx-link tx-code" data-tx-open="behaviour" data-k="${esc(text)}">${esc(text)}</button>`;
    if (col.name === 'class_name' && ix.cls.has(text)) return this._classLink(text, esc);
    return esc(text.length > 220 ? text.slice(0, 220) + '…' : text);
  }
  _dbKey(col) { return col.pk ? '🔑' : col.ref ? '🔗' : col.unique ? '◇' : ''; }

  // One row as the table's columns down the side: key · column · type · value · points to.
  _dbRowHtml(info, row, selfId, esc) {
    return `<div class="tx-scroll"><table class="tx-tbl"><thead><tr><th></th><th>${esc(this._t('db_col'))}</th><th>${esc(this._t('db_type'))}</th><th>${esc(this._t('db_value'))}</th><th>${esc(this._t('db_ref'))}</th></tr></thead><tbody>`
      + info.columns.map(col => `<tr><td>${this._dbKey(col)}</td><td class="tx-code">${esc(col.name)}</td><td class="tx-dim tx-code">${esc(col.type)}${col.notnull ? '' : ' ?'}</td>
          <td>${row ? this._dbCell(info.name, col, row[col.name], selfId, esc) : ''}</td><td class="tx-code">${col.ref ? '→ ' + esc(col.ref) : ''}</td></tr>`).join('')
      + `</tbody></table></div>`;
  }

  _dbHtml(id, db, esc) {
    const used = db.pointed_at_by.filter(t => t.count > 0), empty = db.pointed_at_by.filter(t => !t.count);
    let html = `<div style="font-size:0.84rem; margin-top:8px; max-width:75ch;">${esc(this._t('db_norm', { cols: db.table.columns.length, out: db.points_to.length, tables: db.pointed_at_by.length, used: used.length }))}</div>
      <div class="tx-dim" style="font-size:0.74rem; margin-top:4px;">${esc(this._t('db_key_legend'))}</div>
      <h4>${esc(this._t('db_s_table'))}</h4><div class="tx-tname">game_concepts</div>` + this._dbRowHtml(db.table, db.row, id, esc);
    if (db.points_to.length) {
      html += `<h4>${esc(this._t('db_s_out'))}</h4>`;
      for (const p of db.points_to) html += `<div class="tx-tname">${esc(p.column)} → ${esc(p.table.name)}.${esc(p.ref_column)}</div>` + this._dbRowHtml(p.table, p.row, id, esc);
    }
    html += `<h4>${esc(this._t('db_s_in'))}</h4>`;
    for (const t of used) {
      // the rows across; the column that points here is dropped (it is this concept on every row)
      const cols = t.table.columns.filter(col => col.name !== t.column);
      html += `<div class="tx-tname">${esc(t.table.name)}.${esc(t.column)} → game_concepts <span class="tx-dim" style="font-weight:400;">· ${esc(this._t('db_rows', { n: t.count }))}</span></div>
        <div class="tx-scroll"><table class="tx-tbl"><thead><tr>${cols.map(col => `<th class="tx-code">${this._dbKey(col)} ${esc(col.name)}</th>`).join('')}</tr></thead>
        <tbody>${t.rows.map(r => `<tr>${cols.map(col => `<td>${this._dbCell(t.table.name, col, r[col.name], id, esc)}</td>`).join('')}</tr>`).join('')}</tbody></table></div>
        ${t.count > t.rows.length ? `<div class="tx-dim" style="font-size:0.74rem;">${esc(this._t('db_more', { n: t.count - t.rows.length }))}</div>` : ''}`;
    }
    if (empty.length) html += `<h4>${esc(this._t('db_s_empty'))}</h4><div class="tx-code" style="font-size:0.78rem; line-height:1.7;">${empty.map(t => `${esc(t.table.name)}.${esc(t.column)}`).join('<br>')}</div>`;
    return html;
  }

  _behaviourSheet(code, esc) {
    const ix = this._index(), b = ix.beh.get(code);
    if (!b) return '';
    const c = b.concept_id != null ? ix.concept.get(b.concept_id) : null;
    const others = (b.other || '').split(/,\s*/).filter(Boolean).map(n => ix.byName.get(n) ? this._conceptLink(ix.byName.get(n), esc) : esc(n)).join(', ');
    this._want = { file: b.file, from: Math.max(1, b.line - 6), to: b.line + 44, hit: b.line };
    return `<h3>${esc(b.what)}</h3><div class="tx-dim tx-code">game_engine_behaviours · ${esc(b.code)}</div>
      <h4>${esc(this._t('s_row'))}</h4>` + this._kv([
        [this._t('f_standing'), this._t('beh_' + b.status)], [this._t('f_concept'), c ? this._conceptLink(c, esc) : null, true],
        [this._t('f_suggested'), b.suggested], [this._t(c ? 'f_also' : 'f_nearest'), others || null, true],
        [this._t('f_kind'), b.read ? this._t('beh_is_read') : this._t('beh_is_act')], [this._t('f_who'), this._t('family_' + b.who) || b.who],
        [this._t('f_confidence'), b.confidence], [this._t('f_slice'), b.tag],
        [this._t('f_class'), b.class ? this._classLink(b.class, esc) : null, true], [this._t('f_symbol'), b.symbol],
        [this._t('f_where'), `${b.file}:${b.line}`]], esc)
      + `<h4>${esc(this._t('s_source'))}</h4><pre class="tx-src" data-tx-src>${esc(this._t('loading'))}</pre>`;
  }

  _classSheet(name, esc) {
    const ix = this._index(), k = ix.cls.get(name);
    if (!k) return `<h3 class="tx-code">${esc(name)}</h3>`;
    const chain = [];
    for (let p = k.parent, n = 0; p && n < 12; n++) { chain.push(p); p = ix.cls.has(p) ? ix.cls.get(p).parent : null; }
    const kids = (ix.kids.get(name) || []).slice().sort(), behs = ix.behIn.get(name) || [];
    this._want = { file: k.file, from: k.from, to: k.to, hit: 0 };
    return `<h3 class="tx-code">${esc(k.kind)} ${esc(name)}</h3>
      <div class="tx-crumb">${[name].concat(chain).map((n, i) => i === 0 ? `<strong class="tx-code">${esc(n)}</strong>` : this._classLink(n, esc)).join(' <span class="tx-dim">→</span> ')}</div>
      ` + this._kv([[this._t('f_parent'), k.parent ? this._classLink(k.parent, esc) : this._t('none_parent'), !!k.parent],
                    [this._t('f_children'), kids.length ? kids.map(n => this._classLink(n, esc)).join(', ') : null, true],
                    [this._t('f_where'), `${k.file}:${k.from}–${k.to}`]], esc)
      + (k.doc ? `<h4>${esc(this._t('s_doc'))}</h4><div style="white-space:pre-wrap; font-size:0.84rem;">${esc(k.doc)}</div>` : '')
      + (behs.length ? `<h4>${esc(this._t('s_behaviours_in'))}</h4>` + behs.map(b => this._behaviourRow(b, esc)).join('') : '')
      + `<h4>${esc(this._t('s_source'))}</h4><pre class="tx-src" data-tx-src>${esc(this._t('loading'))}</pre>`;
  }

  // The C++ for the open sheet (game_engine_sources, via the backend).
  async _loadSource() {
    const want = this._want, pre = this.find('[data-tx-src]');
    if (!want || !pre) return;
    const key = `${want.file}:${want.from}:${want.to}`;
    let src = this.sourceCache.get(key);
    if (!src) {
      try {
        const res = await this.auth.fetch('/api/tactic-plans/taxonomy/source?' + new URLSearchParams({ file: want.file, from: want.from, to: want.to }));
        src = res.ok ? await res.json() : null;
      } catch (_) { src = null; }
      if (src) this.sourceCache.set(key, src);
    }
    const now = this.find('[data-tx-src]');
    if (!now || this._want !== want) return;
    if (!src) { now.textContent = this._t('no_source'); return; }
    const esc = (v) => this.escapeHtml(String(v));
    now.innerHTML = src.text.split('\n').map((line, i) => {
      const n = src.from + i;
      return `<span class="${n === want.hit ? 'hit' : ''}"><span class="ln">${n}</span>${esc(line)}</span>`;
    }).join('\n');
    const hit = now.querySelector('.hit');
    if (hit) now.scrollTop = Math.max(0, hit.offsetTop - now.offsetTop - 60);
  }
}
