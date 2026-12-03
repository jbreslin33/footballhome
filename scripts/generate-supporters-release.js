// scripts/generate-supporters-release.js
// The supporters' "press release" poster — words on paper, no illustration (James 12/03: "do we herald those that
// came before then make call to acton?" · "i think this needs to be press release type thing. a poster type
// thing right?" · "we need to craft the message to max effect" · "i think lh does not need fancy graphics").
// Hook → the ones who came before → the turn → the handoff → one step.  133 years = since 1893, the crest's EST
// (James 12/03 "yes 133 lol"), so the crest signs it at the foot.  "United States National Soccer Hall of Fame"
// in full (James 12/03).  "Long before soccer academies, Lighthouse was one" (James 12/03 "Lh was the original model
// of the soccer academy"; basis: lighthouse-history.html — youth pipeline since 1893, 5 McGuire Cups, mig 5312).
// Passed on (James 12/03 "those that built and continue to build lh understood that others would come after them
// and tried to pass it on" · "that its understood that generations need to carry it?", mig 5313); "You belong here." on the handoff (James 12/03 "its your turn and
// you belong here?", mig 5314); "never tied to one nationality or one church. It belongs to the people of Philadelphia." (James 12/03 "Lh
// is not tied to an ethnic group or religion it its tied the people of philadelphia?" · "its beholden to the people of phildaleh?", mig 5315): the paragraph before "Now it's your turn" is the handing-on.
//
// Usage: node scripts/generate-supporters-release.js  →  frontend/images/posts/supporters-release-ad.png (1080²)
const puppeteer = require('puppeteer');
const fs = require('fs');
const path = require('path');
const OUT = path.resolve(__dirname, '..', 'frontend', 'images', 'posts');
const CREST = 'data:image/png;base64,' +
  fs.readFileSync(path.resolve(__dirname, '..', 'frontend', 'images', 'lighthouse-1893-crest.png')).toString('base64');

const INK = '#14161c', NAVY = '#0b1f5c', PAPER = '#f6f2e8';

const html = `<!doctype html><html><head><meta charset="utf-8"><style>
  html,body{margin:0;width:1080px;height:1080px;overflow:hidden;background:${PAPER};}
  .page{box-sizing:border-box;width:1080px;height:1080px;padding:74px 92px 60px;color:${INK};
        font-family:'Liberation Serif','Nimbus Roman',serif;display:flex;flex-direction:column;}
  .slug{display:flex;justify-content:space-between;font-family:'Liberation Sans',Arial,sans-serif;
        font-size:21px;font-weight:700;letter-spacing:3px;}
  .rule{border-top:2px solid ${INK};margin:18px 0 0;}
  h1{font-size:62px;line-height:1.06;margin:34px 0 28px;font-weight:700;letter-spacing:-0.5px;color:${NAVY};}
  p{font-size:30px;line-height:1.34;margin:0 0 18px;}
  .turn{font-weight:700;}
  .cta{margin-top:auto;font-family:'Liberation Sans',Arial,sans-serif;font-size:23px;font-weight:700;
       letter-spacing:2.5px;line-height:1.5;padding:20px 0 0;border-top:2px solid ${INK};
       display:flex;gap:26px;align-items:center;}
  .cta img{width:92px;height:92px;}
  .cta .what{flex:1;}
  .end{font-family:'Liberation Serif',serif;letter-spacing:6px;font-size:24px;}
</style></head><body><div class="page">
  <div class="slug"><span>FOR IMMEDIATE RELEASE</span><span>PHILADELPHIA · DECEMBER 2026</span></div>
  <div class="rule"></div>
  <h1>Lighthouse has been here<br>for 133 years.<br>It’s been waiting for you.</h1>
  <p>Manchester United played on this field. Professional teams called it home. Long before soccer academies, Lighthouse was one: seven members of the United States National Soccer Hall of Fame grew up on it.</p>
  <p>The people who built Lighthouse knew they were only carrying it for a while, and so do the people building it today. Through good times and hard times, each generation carried it, then handed it on.</p>
  <p>Lighthouse was never tied to one nationality or one church. It belongs to the people of Philadelphia. <span class="turn">Now it’s your turn. You belong here.</span> Lighthouse is starting a supporters’ group, and what it becomes is up to the people who come.</p>
  <div class="cta"><img src="${CREST}" alt=""><span class="what">FIRST MEETING · SATURDAY, JANUARY 9 · 7 PM<br>THE BARN · LIGHTHOUSE FIELD · FRONT &amp; ERIE</span><span class="end">###</span></div>
</div></body></html>`;

(async () => {
  const browser = await puppeteer.launch({ args: ['--no-sandbox'] });
  const p = await browser.newPage();
  await p.setViewport({ width: 1080, height: 1080 });
  await p.setContent(html);
  await p.screenshot({ path: path.join(OUT, 'supporters-release-ad.png') });
  console.log('→ supporters-release-ad.png');
  await browser.close();
})();
