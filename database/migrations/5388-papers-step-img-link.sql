-- 5388: 📰 Save as JPG on Newspapers.com clicks a plain link to https://img.newspapers.com/img/img?…&id=<image>…
-- (no download attribute) — seen 12/05 9:36 by mig 5387's report.  That link is now the page: the step hands it to
-- the app, which fetches it with the browser's cookies.  Copy of record: scripts/profiles/lighthouse/phone_step.js.
BEGIN;
UPDATE paper_fetch_policy SET step_script = $fhstep$// 📰 FH Assistant's step for ONE Newspapers.com page (mig 5385) — copy of record; the live copy is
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
  // mig 5387: 12/05 the first real pages clicked Save as JPG and nothing was caught by the anchor/open hooks alone —
  // so catch every way a page can hand over a file, and log what happened (sent with a failure).
  const seen = [];
  const note = t => { if (seen.length < 12) seen.push(String(t).slice(0, 300)); };
  const sendBlob = b => {
    caught = true;
    const fr = new FileReader();
    fr.onload = () => {
      const b64 = String(fr.result).split(',')[1] || '';
      FH.begin(ID, b64.length);
      for (let i = 0; i < b64.length; i += 1 << 20) FH.chunk(ID, b64.substr(i, 1 << 20));
      FH.end(ID);
    };
    fr.onerror = () => say('fail', 'reading the JPG blob failed');
    fr.readAsDataURL(b);
  };
  const origCOU = URL.createObjectURL;
  URL.createObjectURL = function (b) {
    try { note('objectURL ' + (b && b.type) + ' ' + (b && b.size)); if (armed && !caught && b instanceof Blob && (/image/.test(b.type) || b.size > 200000)) sendBlob(b); } catch (e) {}
    return origCOU.apply(this, arguments);
  };
  // mig 5388: 12/05 the real Save as JPG clicks a plain link to https://img.newspapers.com/img/img?…&id=<image>… (no
  // download attribute) — that link IS the page; the app fetches it with the browser's cookies.
  const isFile = a => a && a.href && (a.hasAttribute('download') || /^(blob|data):/.test(a.href) || /\/\/img\.newspapers\.com\/img\//.test(a.href));
  const origClick = HTMLAnchorElement.prototype.click;
  HTMLAnchorElement.prototype.click = function () {
    note('a.click ' + (this.getAttribute('download') || '') + ' ' + (this.href || '').slice(0, 60));
    if (armed && !caught && isFile(this)) { window.__fhSend(this.href); return; }
    return origClick.apply(this, arguments);
  };
  const origDispatch = EventTarget.prototype.dispatchEvent;
  EventTarget.prototype.dispatchEvent = function (ev) {
    if (this instanceof HTMLAnchorElement && ev && ev.type === 'click') {
      note('a.dispatch ' + (this.getAttribute('download') || '') + ' ' + (this.href || '').slice(0, 60));
      if (armed && !caught && isFile(this)) { window.__fhSend(this.href); return true; }
    }
    return origDispatch.apply(this, arguments);
  };
  document.addEventListener('click', e => {
    const a = e.target && e.target.closest && e.target.closest('a[download]');
    if (a && armed && !caught) { e.preventDefault(); window.__fhSend(a.href); }
  }, true);
  const origOpen = window.open;
  window.open = function (u) { note('open ' + u); if (armed && !caught && u) { window.__fhSend(String(u)); return null; } return origOpen.apply(this, arguments); };
  document.addEventListener('submit', e => note('form ' + (e.target && e.target.action)), true);
  let armed = false;                                 // only after Save as JPG is clicked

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
  armed = true;
  jpg.click();
  for (let t = 0; t < 90 && !caught; t++) await sleep(1000);
  if (!caught) say('fail', 'Save as JPG gave no file in 90 s — saw: ' + (seen.join(' ; ') || 'nothing'));
})('__ID__');
$fhstep$ WHERE id = 1;
UPDATE paper_page_fetches SET attempts = 0, last_error = NULL, status = 'queued'
 WHERE last_error LIKE 'Save as JPG gave no file in 90 s%' AND saved_at IS NULL;
COMMIT;
