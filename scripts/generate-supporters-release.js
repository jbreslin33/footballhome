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
// Draft 08 (James 12/03 "put it on the card"): drafts 01–08 in docs/supporters-poster-drafts/; the place, the
// former members, the goals (Open Cup at Lighthouse Field, a first-class youth academy for the children of
// Philadelphia), "belongs to the people of Philadelphia, whoever they are" — say what LH is, never what others aren't.
//
// No "FOR IMMEDIATE RELEASE" (James 12/03 "take out immmediate release"): the club's name heads it.
// "up to the people in it" (James 12/03, mig 5317).  Third and last goal, the pyramid (James 12/03 "Continue to get the
// Mens & Womens 1st teams promoted up the us soccer pyramid. (maybe leave it there?)", mig 5318).  The place: "its a 15 acre sports complex on....and an indoor sports
// complex on 141 West ....in Kensington" (James 12/03, mig 5319; numbers stay in the meeting line).
// Evergreen (James 12/03 "leave out date as we need to keep it live for awhile right?", mig 5328): no month on the
// card, the meeting line = second Saturday of every month (Jan 9 2027 is the second Saturday), "in 2026" not "this year".
// Sign-up, not a schedule (James 12/03 "leave out first meeting. instead we need to have singup to see meetings
// date/time?", mig 5328).
// Usage: node scripts/generate-supporters-release.js  →  frontend/images/posts/supporters-release-ad.png (1080×1350, 4:5)
const puppeteer = require('puppeteer');
const fs = require('fs');
const path = require('path');
const OUT = path.resolve(__dirname, '..', 'frontend', 'images', 'posts');
const CREST = 'data:image/png;base64,' +
  fs.readFileSync(path.resolve(__dirname, '..', 'frontend', 'images', 'lighthouse-1893-crest.png')).toString('base64');

const INK = '#14161c', NAVY = '#0b1f5c', PAPER = '#f6f2e8';

const W = 1080, H = 1350;   // 4:5 — the words are the poster (draft 08 needs the room)
const html = `<!doctype html><html><head><meta charset="utf-8"><style>
  html,body{margin:0;width:${W}px;height:${H}px;overflow:hidden;background:${PAPER};}
  .page{box-sizing:border-box;width:${W}px;height:${H}px;padding:72px 92px 58px;color:${INK};
        font-family:'Liberation Serif','Nimbus Roman',serif;display:flex;flex-direction:column;}
  .slug{display:flex;justify-content:space-between;font-family:'Liberation Sans',Arial,sans-serif;
        font-size:21px;font-weight:700;letter-spacing:3px;}
  .rule{border-top:2px solid ${INK};margin:18px 0 0;}
  h1{font-size:62px;line-height:1.06;margin:36px 0 28px;font-weight:700;letter-spacing:-0.5px;color:${NAVY};}
  p{font-size:29px;line-height:1.34;margin:0 0 19px;}
  .turn{font-weight:700;}
  .cta{margin-top:auto;font-family:'Liberation Sans',Arial,sans-serif;font-size:23px;font-weight:700;
       letter-spacing:2.5px;line-height:1.5;padding:20px 0 0;border-top:2px solid ${INK};
       display:flex;gap:26px;align-items:center;}
  .cta img{width:92px;height:92px;}
  .cta .what{flex:1;}
  .end{font-family:'Liberation Serif',serif;letter-spacing:6px;font-size:24px;}
</style></head><body><div class="page">
  <div class="slug"><span>LIGHTHOUSE SOCCER CLUB</span><span>PHILADELPHIA</span></div>
  <div class="rule"></div>
  <h1>Lighthouse has been here<br>for 133 years.<br>It’s been waiting for you.</h1>
  <p>It’s a 15-acre sports complex on Erie Avenue and an indoor one on West Somerset Street, in Kensington, where people box, play basketball, train in jiu-jitsu and play soccer.</p>
  <p>Lighthouse always thought big and did big things. Manchester United played on that field. Long before soccer academies, Lighthouse was one: seven members of the United States National Soccer Hall of Fame grew up there.</p>
  <p class="turn">Former members have come back and cried to find it still here.</p>
  <p>Lighthouse still thinks big. The goals: keep moving the men’s and women’s first teams up the U.S. soccer pyramid, host a professional team at Lighthouse Field in the U.S. Open Cup, and build a first-class youth academy for the children of Philadelphia.</p>
  <p>The people who built Lighthouse knew they were only carrying it for a while, and so do the people building it today. Through good times and hard times, each generation carried it, then handed it on.</p>
  <p>It belongs to the people of Philadelphia, whoever they are and wherever they come from. <span class="turn">Now it’s your turn. You belong here.</span> Lighthouse is starting a supporters’ group, and what it becomes is up to the people in it.</p>
  <div class="cta"><img src="${CREST}" alt=""><span class="what">SIGN UP FOR MEETING DATES &amp; TIMES<br>THE BARN · LIGHTHOUSE FIELD · 199 E ERIE AVE</span><span class="end">###</span></div>
</div></body></html>`;

(async () => {
  const browser = await puppeteer.launch({ args: ['--no-sandbox'] });
  const p = await browser.newPage();
  await p.setViewport({ width: W, height: H });
  await p.setContent(html);
  await p.screenshot({ path: path.join(OUT, 'supporters-release-ad.png') });
  console.log('→ supporters-release-ad.png');
  await browser.close();
})();
