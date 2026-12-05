-- 5385: 📰 FH Assistant fetches the Newspapers.com pages for Lighthouse in the Papers.
-- Owner 2026-12-05: "can we do newspapers.com lighthouse history from my phone like we did the books? since its
-- just a download?" → "yes build it in fh assistant".
--
-- Until now the laptop's Chrome ran scripts/profiles/lighthouse/page_runner.js (queue in its localStorage) and a
-- laptop cron moved each JPG to the server (home network only).  Now the queue is here, the phone app's own browser
-- (signed in to Newspapers.com once) opens each page and runs step_script, and the JPG goes straight to
-- /api/paper-pages/device/save, which writes it into archive/newspapers-fullres/lighthouse/ under the site's own
-- Save as JPG name plus lh_hits_phone_<id>.json — crop_pages.py and arrived_markers.py read them unchanged.
--
-- Queue = every Newspapers.com mention of the Lighthouse profile up to 1990 (post-1990 is cited without an image,
-- copyright).  The 350 pages the laptop already brought (lh_hits_*.json on 12/05) start as saved.
-- Pace = the laptop runner's: one page at a time, a minute between pages, a 10-minute pause after 3 failures in a
-- row (background fetching hit 429s and a Cloudflare check on 12/01).
BEGIN;

CREATE TABLE IF NOT EXISTS paper_fetch_policy (
    id                   integer PRIMARY KEY CHECK (id = 1),
    is_on                boolean NOT NULL DEFAULT true,
    gap_seconds          integer NOT NULL DEFAULT 60,
    load_timeout_seconds integer NOT NULL DEFAULT 180,
    fail_pause_seconds   integer NOT NULL DEFAULT 600,
    fails_before_pause   integer NOT NULL DEFAULT 3,
    max_attempts         integer NOT NULL DEFAULT 3,
    claim_seconds        integer NOT NULL DEFAULT 600,
    page_url_template    text NOT NULL,
    archive_subdir       text NOT NULL CHECK (archive_subdir ~ '^[a-z0-9-]+$'),
    step_script          text NOT NULL,
    off_message          text NOT NULL,
    done_message         text NOT NULL
);

CREATE TABLE IF NOT EXISTS paper_page_fetches (
    id                serial PRIMARY KEY,
    mention_id        integer NOT NULL UNIQUE REFERENCES profile_mentions(id) ON DELETE CASCADE,
    image_id          text NOT NULL UNIQUE,
    status            text NOT NULL DEFAULT 'queued' CHECK (status IN ('queued', 'saved', 'failed')),
    attempts          integer NOT NULL DEFAULT 0,
    claimed_at        timestamptz,
    claimed_device_id integer REFERENCES phone_relay_devices(id) ON DELETE SET NULL,
    last_error        text,
    title             text,
    file_name         text,
    bytes             integer,
    hit_count         integer,
    saved_at          timestamptz,
    created_at        timestamptz NOT NULL DEFAULT now()
);
CREATE INDEX IF NOT EXISTS paper_page_fetches_queued_idx ON paper_page_fetches (status) WHERE status = 'queued';

INSERT INTO paper_fetch_policy (id, page_url_template, archive_subdir, step_script, off_message, done_message)
VALUES (1, 'https://www.newspapers.com/image/{id}/?terms=Lighthouse', 'lighthouse', $fhstep$// 📰 FH Assistant's step for ONE Newspapers.com page (mig 5385) — copy of record; the live copy is
// paper_fetch_policy.step_script, which the app gets with every page (change it by migration, no app update).
// Same clicks as the laptop page_runner.js: wait for the viewer, record the "Lighthouse" hit boxes,
// Print/Download → Entire Page → Save as JPG — but the JPG is caught here and handed to the app (window.FH),
// which sends it to Football Home.  __ID__ is replaced with the image id by the app.
// FH bridge: event(id, kind, text) kinds: meta (JSON rec) | url (http link to download natively) | fail | signin
//            begin(id, len) / chunk(id, part) / end(id)  — the JPG as base64, in 1 MB parts
(async function (ID) {
  if (window.__fhStep === ID) return;               // onPageFinished can fire twice
  window.__fhStep = ID;
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  const btn = re => [...document.querySelectorAll('button,a,[role=button]')].find(b => re.test((b.textContent || '').trim()));
  const say = (k, v) => FH.event(ID, k, typeof v === 'string' ? v : JSON.stringify(v));

  let caught = false;
  const send = async href => {
    if (/^https?:/.test(href)) { say('url', href); return; }   // a real link: the app fetches it with the cookies
    try {
      const buf = new Uint8Array(await (await fetch(href)).arrayBuffer());
      let s = ''; for (let i = 0; i < buf.length; i += 0x8000) s += String.fromCharCode.apply(null, buf.subarray(i, i + 0x8000));
      const b64 = btoa(s); s = '';
      FH.begin(ID, b64.length);
      for (let i = 0; i < b64.length; i += 1 << 20) FH.chunk(ID, b64.substr(i, 1 << 20));
      FH.end(ID);
    } catch (e) { say('fail', 'reading the JPG: ' + e.message); }
  };
  window.__fhSend = href => { if (!caught) { caught = true; send(href); } };   // the app's download listener calls this
  const origClick = HTMLAnchorElement.prototype.click;
  HTMLAnchorElement.prototype.click = function () {
    if (!caught && this.href && (this.hasAttribute('download') || /^(blob|data):/.test(this.href))) { window.__fhSend(this.href); return; }
    return origClick.apply(this, arguments);
  };
  document.addEventListener('click', e => {
    const a = e.target && e.target.closest && e.target.closest('a[download]');
    if (a && !caught) { e.preventDefault(); window.__fhSend(a.href); }
  }, true);
  const origOpen = window.open;
  window.open = function (u) { if (!caught && u && /\.jpe?g|download|blob:/i.test(String(u))) { window.__fhSend(String(u)); return null; } return origOpen.apply(this, arguments); };

  let ok = false;
  for (let t = 0; t < 40; t++) {
    await sleep(1500);
    if (btn(/^Print\/Download$/) && document.querySelector('svg image, svg rect.hit')) { ok = true; break; }
    if (/\/signin|\/login/.test(location.pathname) || (t > 6 && btn(/^Sign ?in$/i) && !btn(/^Print\/Download$/))) {
      say('signin', 'Newspapers.com wants you signed in'); return;
    }
  }
  if (!ok) { say('fail', 'the page viewer never finished loading'); return; }
  await sleep(2500);
  const rects = [...document.querySelectorAll('svg rect.hit')];
  const im = document.querySelector('svg image');
  say('meta', {
    w: im ? +im.getAttribute('width') : null, h: im ? +im.getAttribute('height') : null,
    title: document.title.split(' at Newspapers')[0].split(' - Newspapers.com')[0],
    hits: rects.map(r => [+r.getAttribute('x'), +r.getAttribute('y'), +r.getAttribute('width'), +r.getAttribute('height')])
  });
  btn(/^Print\/Download$/).click(); await sleep(2000);
  const ent = btn(/^Entire Page$/); if (!ent) { say('fail', 'no Entire Page button'); return; }
  ent.click(); await sleep(2000);
  const jpg = btn(/^Save as JPG$/); if (!jpg) { say('fail', 'no Save as JPG button'); return; }
  jpg.click();
  for (let t = 0; t < 90 && !caught; t++) await sleep(1000);
  if (!caught) say('fail', 'Save as JPG gave no file in 90 s');
})('__ID__');
$fhstep$,
        'Newspaper pages are switched off on Football Home.',
        'Every newspaper page on the list is in. 🎉')
ON CONFLICT (id) DO UPDATE SET step_script = EXCLUDED.step_script;

INSERT INTO paper_page_fetches (mention_id, image_id)
SELECT DISTINCT ON (m.source_ref) m.id, m.source_ref
  FROM profile_mentions m JOIN profiles p ON p.id = m.profile_id
 WHERE m.source = 'newspapers.com' AND m.source_ref ~ '^[0-9]+$' AND (m.year IS NULL OR m.year <= 1990)
 ORDER BY m.source_ref, m.id
ON CONFLICT DO NOTHING;

UPDATE paper_page_fetches f SET status = 'saved', saved_at = now()
  FROM (VALUES
  ('1135349738'),
  ('145279349'),
  ('146813386'),
  ('146814061'),
  ('146815285'),
  ('146819783'),
  ('146826855'),
  ('146827400'),
  ('146827632'),
  ('146828080'),
  ('146828808'),
  ('146830158'),
  ('146830238'),
  ('146830949'),
  ('146831039'),
  ('146831336'),
  ('146831562'),
  ('146832129'),
  ('146832189'),
  ('146832361'),
  ('146833069'),
  ('146840600'),
  ('146841015'),
  ('150211118'),
  ('150211130'),
  ('150211634'),
  ('150211680'),
  ('150214810'),
  ('162304555'),
  ('162306347'),
  ('162308120'),
  ('162310803'),
  ('162312130'),
  ('162314908'),
  ('162315212'),
  ('162315225'),
  ('162315352'),
  ('162409173'),
  ('162475775'),
  ('163218157'),
  ('163773646'),
  ('163789017'),
  ('163898454'),
  ('163899506'),
  ('163919397'),
  ('164043906'),
  ('164183131'),
  ('164205596'),
  ('164209298'),
  ('164215426'),
  ('166965465'),
  ('166969114'),
  ('166973669'),
  ('167234547'),
  ('167511422'),
  ('167953992'),
  ('167954865'),
  ('167958532'),
  ('167958564'),
  ('167961318'),
  ('167963141'),
  ('167964833'),
  ('167965395'),
  ('167965756'),
  ('167968649'),
  ('167969474'),
  ('167971965'),
  ('167973877'),
  ('167974437'),
  ('168089722'),
  ('168160428'),
  ('168207609'),
  ('168401231'),
  ('168410962'),
  ('168416885'),
  ('168442684'),
  ('168566326'),
  ('168731101'),
  ('168731477'),
  ('168752389'),
  ('168997078'),
  ('169016004'),
  ('169052695'),
  ('169059169'),
  ('169061002'),
  ('169062568'),
  ('169073389'),
  ('169073895'),
  ('169079262'),
  ('169142894'),
  ('169227977'),
  ('169243084'),
  ('169995788'),
  ('170019057'),
  ('170603782'),
  ('170616856'),
  ('170633420'),
  ('170635898'),
  ('170637178'),
  ('170652080'),
  ('170661817'),
  ('170663936'),
  ('170665004'),
  ('170666093'),
  ('170668332'),
  ('170682752'),
  ('170688642'),
  ('170690047'),
  ('170690900'),
  ('170692349'),
  ('170693229'),
  ('170708820'),
  ('170734921'),
  ('170735044'),
  ('170735082'),
  ('170735404'),
  ('170735677'),
  ('170736133'),
  ('170737556'),
  ('170737706'),
  ('170738068'),
  ('170738784'),
  ('170738943'),
  ('170739348'),
  ('170739377'),
  ('170739378'),
  ('170740027'),
  ('170740135'),
  ('170740287'),
  ('170740426'),
  ('170741330'),
  ('170741475'),
  ('170741641'),
  ('170741908'),
  ('170742687'),
  ('170742850'),
  ('170744919'),
  ('170746198'),
  ('170748956'),
  ('170751113'),
  ('170772436'),
  ('170772498'),
  ('170809386'),
  ('171008766'),
  ('171010197'),
  ('171018343'),
  ('171020904'),
  ('171021767'),
  ('171023167'),
  ('171024904'),
  ('171026170'),
  ('171028761'),
  ('171029218'),
  ('171029976'),
  ('171030659'),
  ('171033569'),
  ('171035018'),
  ('171035041'),
  ('171038388'),
  ('171039491'),
  ('171040247'),
  ('171044783'),
  ('171049786'),
  ('171051522'),
  ('171057301'),
  ('171060060'),
  ('171066715'),
  ('171068516'),
  ('171071334'),
  ('171071400'),
  ('171072318'),
  ('171072673'),
  ('171077321'),
  ('171079392'),
  ('171079923'),
  ('171080799'),
  ('171080812'),
  ('171091434'),
  ('171095376'),
  ('171103974'),
  ('171105576'),
  ('171108691'),
  ('171114537'),
  ('171348058'),
  ('171352727'),
  ('171353084'),
  ('171371830'),
  ('171578885'),
  ('172170781'),
  ('172184986'),
  ('172245541'),
  ('172289492'),
  ('172308231'),
  ('172457557'),
  ('172530134'),
  ('172533417'),
  ('172548520'),
  ('172558970'),
  ('172568689'),
  ('172574067'),
  ('172752390'),
  ('172754304'),
  ('172768480'),
  ('172772000'),
  ('172784688'),
  ('172788074'),
  ('172792124'),
  ('172794924'),
  ('172796098'),
  ('172805807'),
  ('172810367'),
  ('172811242'),
  ('172825867'),
  ('172828480'),
  ('172836571'),
  ('172837635'),
  ('172839883'),
  ('172841776'),
  ('172848165'),
  ('172848767'),
  ('172857229'),
  ('172870820'),
  ('172873306'),
  ('172874167'),
  ('172874323'),
  ('172878246'),
  ('172881160'),
  ('172882189'),
  ('172883324'),
  ('172891174'),
  ('172896872'),
  ('172904322'),
  ('172906625'),
  ('172911203'),
  ('172912507'),
  ('172913729'),
  ('172917980'),
  ('172925503'),
  ('172926469'),
  ('172928613'),
  ('172929198'),
  ('172930376'),
  ('172930449'),
  ('172931783'),
  ('172932942'),
  ('172935642'),
  ('172935738'),
  ('172938503'),
  ('172947882'),
  ('172953777'),
  ('172963340'),
  ('172965027'),
  ('172971043'),
  ('172979645'),
  ('172981270'),
  ('172982273'),
  ('172982913'),
  ('172986778'),
  ('172989182'),
  ('172991497'),
  ('172991942'),
  ('172998209'),
  ('172999162'),
  ('173010972'),
  ('173011214'),
  ('173011568'),
  ('173019963'),
  ('173021541'),
  ('173022475'),
  ('173022631'),
  ('173025401'),
  ('173029739'),
  ('173031726'),
  ('173032613'),
  ('173038201'),
  ('173045282'),
  ('173047944'),
  ('173051967'),
  ('173054620'),
  ('173062140'),
  ('173062398'),
  ('173067604'),
  ('173090754'),
  ('173094272'),
  ('173096482'),
  ('173098521'),
  ('173101821'),
  ('173105416'),
  ('173108985'),
  ('173111369'),
  ('173114476'),
  ('173117410'),
  ('173122238'),
  ('173128637'),
  ('173155739'),
  ('173196052'),
  ('173229417'),
  ('173229760'),
  ('173230914'),
  ('173233060'),
  ('173239817'),
  ('173245344'),
  ('173272570'),
  ('173279204'),
  ('173279939'),
  ('173296275'),
  ('173309382'),
  ('173318415'),
  ('173325298'),
  ('173327451'),
  ('173340410'),
  ('173340576'),
  ('173349400'),
  ('173371251'),
  ('173374544'),
  ('173383435'),
  ('173386516'),
  ('173412324'),
  ('173418371'),
  ('173426378'),
  ('173426700'),
  ('173430062'),
  ('173459897'),
  ('173478569'),
  ('173492779'),
  ('173493486'),
  ('173498270'),
  ('173521759'),
  ('173530419'),
  ('173568326'),
  ('173617852'),
  ('173811405'),
  ('173857513'),
  ('173870862'),
  ('176150034'),
  ('176153061'),
  ('176183666'),
  ('176280147'),
  ('176292899'),
  ('176299227'),
  ('176312918'),
  ('176375331'),
  ('176389903'),
  ('46379910'),
  ('46488112'),
  ('64120156'),
  ('818532659'),
  ('818533062'),
  ('818539626'),
  ('818539695')
  ) AS d(image_id)
 WHERE f.image_id = d.image_id AND f.status = 'queued';

-- FH Assistant 1.9 (versionCode 10): the 📰 Newspaper pages screen; phones ≥1.5 get the one-tap update.
INSERT INTO phone_app_releases (version_code, version_name, apk_url, notes)
SELECT 10, '1.9', (SELECT apk_url FROM phone_app_releases ORDER BY version_code DESC LIMIT 1),
       'FH Assistant: 📰 fetches the Newspapers.com pages for Lighthouse in the Papers'
 WHERE NOT EXISTS (SELECT 1 FROM phone_app_releases WHERE version_code = 10);

COMMIT;
