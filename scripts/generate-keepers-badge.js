// scripts/generate-keepers-badge.js
// The Lighthouse Keepers' badge + the supporters' ad, still and animated
// (James 11/30: "do we have logo of a lighthosue keeper" · "can we make one
// if not that is not hokey lol and have the same light beam rotation too to
// look coool" · "have rocks in the water and boats").
//
// Flat silhouettes, no cartoon: the keeper stands on the lighthouse gallery,
// lantern in hand, the tower on its rocks, rocks and boats in the water, a
// faint Philadelphia skyline on the horizon.  The light turns like a real
// one seen from the side: the two beams sweep out to each side, shorten as
// they swing toward / away from you, and the lantern flares when a beam
// points at you.  Card beams carry on past the badge.  Club blue / gold.
// A placeholder until the members design their own badge.
//
// Usage: node scripts/generate-keepers-badge.js [--no-video]
//   → frontend/images/posts/keepers-badge.png   (badge, transparent, 1000²)
//     frontend/images/posts/supporters-ad.png   (ad card, 1080²)
//     frontend/images/posts/supporters-ad.mp4   (ad card, light turning, 8 s loop)
//   The MP4 is encoded with ffmpeg in the footballhome_builder container.
const puppeteer = require('puppeteer');
const fs = require('fs'), path = require('path'), os = require('os');
const { execFileSync } = require('child_process');
const OUT = path.resolve(__dirname, '..', 'frontend', 'images', 'posts');

const NAVY = '#0b1f5c', GOLD = '#f5d442', INK = '#060d24', LIGHT = '#ffd25a';

// Fixed "random" stars so every frame matches.
function stars() {
  let s = 7, out = '';
  const rnd = () => (s = (s * 9301 + 49297) % 233280) / 233280;
  for (let i = 0; i < 70; i++) {
    const x = 130 + rnd() * 740, y = 150 + rnd() * 470, r = 0.8 + rnd() * 1.8;
    out += `<circle cx="${x.toFixed(1)}" cy="${y.toFixed(1)}" r="${r.toFixed(2)}" fill="#fff" opacity="${(0.25 + rnd() * 0.6).toFixed(2)}"/>`;
  }
  return out;
}
const STARS = stars();

// Two opposite beams from (cx, cy), seen from the side at turn angle th:
// each reaches len·|cos th| to its side; the spread grows with distance.
function beams(cx, cy, th, len, alpha, id) {
  const reach = len * Math.abs(Math.cos(th));
  if (reach < 4) return '';
  const side = Math.sign(Math.cos(th)) || 1;
  const one = (dir) => {
    const x2 = cx + dir * reach, w0 = 10, w1 = 10 + reach * 0.2;
    return `<linearGradient id="${id}${dir > 0 ? 'r' : 'l'}" gradientUnits="userSpaceOnUse" x1="${cx}" y1="0" x2="${x2}" y2="0">
        <stop offset="0" stop-color="${LIGHT}" stop-opacity="${alpha}"/>
        <stop offset="0.55" stop-color="${LIGHT}" stop-opacity="${alpha * 0.35}"/>
        <stop offset="1" stop-color="${LIGHT}" stop-opacity="0"/></linearGradient>
      <polygon points="${cx},${cy - w0} ${x2},${cy - w1} ${x2},${cy + w1} ${cx},${cy + w0}" fill="url(#${id}${dir > 0 ? 'r' : 'l'})"/>`;
  };
  return one(side) + one(-side);
}

// The badge, in its own 1000×1000 frame; lantern at (500, 370).
// ring: the words round the badge — the placeholder badge says THE LIGHTHOUSE KEEPERS (the working name); the ad
// card says no name (James 12/01 "we don't use a name for group yet"; the members name it).
const KEEPERS_RING = { top: 'THE LIGHTHOUSE KEEPERS', bottom: 'KEEP THE LIGHT BURNING · 1893' };
const AD_RING = { top: 'LIGHTHOUSE SUPPORTERS', bottom: 'KEEP THE LIGHT BURNING · 1893' };
function badge(th, ring = KEEPERS_RING) {
  const flare = Math.pow(Math.abs(Math.sin(th)), 6);
  const stripes = [[470, 520], [570, 620], [670, 715]].map(([a, b]) => {
    const w = (y) => 38 + (y - 420) * (60 - 38) / (715 - 420);   // half-width at y
    return `<polygon points="${500 - w(a)},${a} ${500 + w(a)},${a} ${500 + w(b)},${b} ${500 - w(b)},${b}" fill="${NAVY}"/>`;
  }).join('');
  const posts = Array.from({ length: 9 }, (_, i) => 446 + i * 13.5).map(x =>
    `<rect x="${x}" y="388" width="2.5" height="22" fill="${INK}"/>`).join('');
  const rock = (pts, foam) => `<polygon points="${pts}" fill="#0a1433"/>${foam ? `<path d="${foam}" stroke="#cfe0ff" stroke-width="2" fill="none" opacity="0.35"/>` : ''}`;
  return `
  <defs>
    <clipPath id="scene"><circle cx="500" cy="500" r="372"/></clipPath>
    <radialGradient id="sky" cx="50%" cy="80%" r="75%"><stop offset="0" stop-color="#1d3f94"/><stop offset="0.6" stop-color="#0f2766"/><stop offset="1" stop-color="#081638"/></radialGradient>
    <linearGradient id="sea" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#10276a"/><stop offset="1" stop-color="#050d26"/></linearGradient>
    <radialGradient id="glow"><stop offset="0" stop-color="${LIGHT}" stop-opacity="1"/><stop offset="0.35" stop-color="${LIGHT}" stop-opacity="0.5"/><stop offset="1" stop-color="${LIGHT}" stop-opacity="0"/></radialGradient>
    <path id="arcTop" d="M 72,500 A 428,428 0 0,1 928,500"/>
    <path id="arcBot" d="M 86,500 A 414,414 0 0,0 914,500"/>
  </defs>
  <circle cx="500" cy="500" r="478" fill="${NAVY}" stroke="${GOLD}" stroke-width="10"/>
  <g clip-path="url(#scene)">
    <rect x="0" y="0" width="1000" height="1000" fill="url(#sky)"/>
    ${STARS}
    <!-- Philadelphia on the horizon -->
    <path d="M150,640 v-14 h18 v-30 h10 v-22 h6 v22 h10 v44 h14 v-58 h16 v58 h12 v-26 h14 v26 h20 v-40 h8 l4,-14 l4,14 h8 v40 h40 v-18 h22 v18 h30 V640 Z" fill="#0c1d4c" opacity="0.85"/>
    <rect x="0" y="640" width="1000" height="400" fill="url(#sea)"/>
    <g stroke="#9db8ff" stroke-width="2" opacity="0.18" fill="none">
      <path d="M170,668 q20,-6 40,0 t40,0"/><path d="M640,662 q20,-6 40,0 t40,0"/><path d="M300,700 q24,-7 48,0 t48,0"/>
      <path d="M690,735 q24,-7 48,0 t48,0"/><path d="M200,790 q24,-7 48,0 t48,0"/><path d="M560,820 q24,-7 48,0 t48,0"/>
    </g>
    ${beams(500, 370, th, 620, 0.85, 'bb')}
    <!-- boats -->
    <g fill="${INK}">
      <path d="M196,682 h66 l-10,12 h-48 Z"/><rect x="227" y="618" width="2.5" height="64"/>
      <path d="M231,622 L231,678 L262,678 Z" fill="#dfe8ff" opacity="0.55"/><path d="M226,630 L226,678 L203,678 Z" fill="#dfe8ff" opacity="0.4"/>
      <path d="M742,700 h74 l-12,13 h-52 Z"/><rect x="760" y="684" width="24" height="16"/><rect x="772" y="664" width="2.5" height="22"/>
      <rect x="764" y="688" width="5" height="5" fill="${LIGHT}" opacity="0.9"/>
    </g>
    <!-- rocks in the water -->
    ${rock('268,760 284,744 300,748 312,738 326,752 332,766', 'M272,764 q30,-8 58,0')}
    ${rock('706,752 718,738 734,742 744,730 758,746 764,758', 'M708,756 q28,-8 54,0')}
    ${rock('786,800 798,790 812,794 822,786 832,804', 'M788,804 q22,-6 42,0')}
    <!-- the lighthouse's own rocks -->
    <polygon points="372,742 398,716 430,712 452,700 548,700 578,712 610,716 636,744 600,756 400,756" fill="#0a1433"/>
    <path d="M378,746 q60,-12 120,-4 t118,2" stroke="#cfe0ff" stroke-width="2" fill="none" opacity="0.3"/>
    <!-- tower -->
    <polygon points="462,420 538,420 560,715 440,715" fill="#f4f6ff"/>
    ${stripes}
    <rect x="490" y="452" width="8" height="12" fill="${INK}" opacity="0.7"/><rect x="502" y="548" width="8" height="12" fill="#f4f6ff" opacity="0.8"/>
    <rect x="482" y="676" width="36" height="39" rx="18" ry="18" fill="${INK}"/>
    <!-- lantern room, roof -->
    <rect x="468" y="330" width="64" height="80" fill="${LIGHT}"/>
    <g fill="${NAVY}"><rect x="468" y="330" width="64" height="5"/><rect x="483" y="330" width="4" height="80"/><rect x="498" y="330" width="4" height="80"/><rect x="513" y="330" width="4" height="80"/></g>
    <path d="M458,332 Q500,268 542,332 Z" fill="${INK}" stroke="#6f8fe0" stroke-width="2"/><rect x="498" y="262" width="4" height="22" fill="${INK}" stroke="#6f8fe0" stroke-width="1"/><circle cx="500" cy="262" r="6" fill="${INK}" stroke="#6f8fe0" stroke-width="1.5"/>
    <!-- the keeper: on the gallery, lantern held out -->
    <g fill="${INK}">
      <circle cx="551" cy="358" r="8"/>
      <path d="M541,353 q10,-11 20,0 l6,2 l-1,3 h-26 Z"/>
      <path d="M540,370 q11,-6 22,0 l5,40 h-32 Z"/>
      <path d="M560,372 l20,12 l-2,5 l-21,-9 Z"/>
      <path d="M580,384 v6" stroke="${INK}" stroke-width="2"/>
      <rect x="575" y="390" width="10" height="12" rx="2"/>
    </g>
    <rect x="577" y="392" width="6" height="8" fill="${LIGHT}"/>
    <circle cx="580" cy="396" r="14" fill="url(#glow)" opacity="0.7"/>
    <!-- gallery + railing, in front of the keeper's legs -->
    <rect x="436" y="408" width="128" height="12" fill="${INK}"/>
    <rect x="440" y="386" width="120" height="4" fill="${INK}"/>${posts}
    <!-- the light -->
    <circle cx="500" cy="370" r="${(46 + 90 * flare).toFixed(1)}" fill="url(#glow)" opacity="${(0.55 + 0.45 * flare).toFixed(2)}"/>
  </g>
  <circle cx="500" cy="500" r="374" fill="none" stroke="${GOLD}" stroke-width="6"/>
  <text font-family="Liberation Sans, Arial, sans-serif" font-weight="700" font-size="62" letter-spacing="5" fill="#fff">
    <textPath href="#arcTop" startOffset="50%" text-anchor="middle" dominant-baseline="central">${ring.top}</textPath></text>
  <text font-family="Liberation Sans, Arial, sans-serif" font-weight="700" font-size="40" letter-spacing="6" fill="${GOLD}">
    <textPath href="#arcBot" startOffset="50%" text-anchor="middle" dominant-baseline="central">${ring.bottom}</textPath></text>
  <g fill="${GOLD}"><path d="M60,500 l9,-6 l9,6 l-9,6 Z"/><path d="M922,500 l9,-6 l9,6 l-9,6 Z"/></g>`;
}

// The neighbourhood roll call (James 11/30: "our audience is hipsters that live in center city, northern liberties,
// fishtown, east and west kensington, etc" · "a neigbhoorhood dump is warranted" · "add brewerytown and olde kensington").
const HOODS = [
  'FISHTOWN · NORTHERN LIBERTIES · OLDE KENSINGTON · EAST KENSINGTON',
  'WEST KENSINGTON · PORT RICHMOND · BREWERYTOWN · FAIRMOUNT',
  'CENTER CITY · OLD CITY · QUEEN VILLAGE · SOUTH STREET · GRAD HOSPITAL',
];
// The lighthouse scene's ads (James 12/01 "maybe more as proposasl so we can pick best one" · "take a bunch of shots").
const VARIANTS = [
  { file: 'supporters-ad.png', headline: 'YOUR LOCAL CLUB.', lines: HOODS },
  { file: 'supporters-saturday-ad.png', headline: 'SATURDAY NIGHT.', size: 80, lineSize: 24,
    lines: ['YOUR LOCAL CLUB · YOUR NEIGHBOURS · A GAME ON', 'SECOND SATURDAY OF EVERY MONTH · 7 PM · FREE'] },
  // James 12/01 "should we be NEW SOCCER CLUB Supporters goupr forming?" · "in PHILADELPHIA?": the news is the group
  // forming — the club is the old one.
  { file: 'supporters-forming-ad.png', headline: 'NOW FORMING.', size: 86, lineSize: 26,
    lines: ['A PHILADELPHIA SUPPORTERS\u2019 GROUP', 'NOT A NEW CLUB: THE OLDEST ONE'] },
  { file: 'supporters-your-turn-ad.png', headline: '1893. YOUR TURN.', size: 80, lineSize: 24,
    lines: ['EVERY GENERATION KEPT THIS CLUB GOING', 'NOW IT\u2019S YOURS · A SUPPORTERS\u2019 GROUP STARTS HERE'] },
];
const BX = 540 - 330, BY = 40, BS = 0.66;              // badge on the card
const LX = BX + 500 * BS, LY = BY + 370 * BS;          // lantern on the card

function card(th, v = VARIANTS[0]) {
  return `<svg xmlns="http://www.w3.org/2000/svg" width="1080" height="1080" viewBox="0 0 1080 1080">
  <defs><radialGradient id="bg" cx="50%" cy="36%" r="70%"><stop offset="0" stop-color="#1a3a8a"/><stop offset="0.5" stop-color="#0d2247"/><stop offset="1" stop-color="#050c1f"/></radialGradient></defs>
  <rect width="1080" height="1080" fill="url(#bg)"/>
  ${beams(LX, LY, th, 760, 0.42, 'cb')}
  <g transform="translate(${BX},${BY}) scale(${BS})">${badge(th, AD_RING)}</g>
  <g font-family="Liberation Sans, Arial, sans-serif" text-anchor="middle" fill="#fff">
    <text x="540" y="768" font-size="23" font-weight="700" letter-spacing="7" fill="${GOLD}">AMERICA'S OLDEST ACTIVE SOCCER CLUB · SINCE 1893</text>
    <text x="540" y="846" font-size="${v.size || 76}" font-weight="700" letter-spacing="1">${v.headline}</text>
    ${v.lines.map((line, i) => `<text x="540" y="${892 + i * 32}" font-size="${v.lineSize || 20}" font-weight="700" letter-spacing="2" fill="${GOLD}" opacity="0.92">${line}</text>`).join('')}
    <rect x="210" y="984" width="660" height="60" rx="30" fill="${GOLD}"/>
    <text x="540" y="1024" font-size="27" font-weight="700" letter-spacing="2" fill="#0a1628">FIRST MEETING · SAT JAN 9 · THE BARN</text>
  </g>
  <rect width="1080" height="12" fill="${GOLD}"/><rect y="1068" width="1080" height="12" fill="${GOLD}"/>
</svg>`;
}

const page = (svg, w, h, transparent) => `<!doctype html><html><head><meta charset="utf-8"><style>
html,body{margin:0;width:${w}px;height:${h}px;overflow:hidden;background:${transparent ? 'transparent' : '#050c1f'}}</style></head><body>${svg}</body></html>`;

(async () => {
  const browser = await puppeteer.launch({ args: ['--no-sandbox'] });
  const p = await browser.newPage();
  const STILL = 0.25;   // a quarter-turn off square: beams long, a little flare

  await p.setViewport({ width: 1000, height: 1000 });
  await p.setContent(page(`<svg xmlns="http://www.w3.org/2000/svg" width="1000" height="1000" viewBox="0 0 1000 1000">${badge(STILL)}</svg>`, 1000, 1000, true));
  await p.screenshot({ path: path.join(OUT, 'keepers-badge.png'), omitBackground: true });

  await p.setViewport({ width: 1080, height: 1080 });
  for (const v of VARIANTS) {
    await p.setContent(page(card(STILL, v), 1080, 1080));
    await p.screenshot({ path: path.join(OUT, v.file) });
  }
  console.log('→ keepers-badge.png, ' + VARIANTS.map(v => v.file).join(', '));

  if (!process.argv.includes('--no-video')) {
    const FPS = 30, SECS = 8, N = FPS * SECS;          // one full turn = 8 s
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'keepers-'));
    for (let i = 0; i < N; i++) {
      await p.setContent(page(card(STILL + (2 * Math.PI * i) / N), 1080, 1080));
      await p.screenshot({ path: path.join(dir, `f${String(i).padStart(4, '0')}.jpg`), type: 'jpeg', quality: 92 });
    }
    const C = 'footballhome_builder', CD = '/tmp/keepers-frames';
    execFileSync('sudo', ['-n', 'podman', 'exec', C, 'rm', '-rf', CD]);
    execFileSync('sudo', ['-n', 'podman', 'cp', dir, `${C}:${CD}`]);
    execFileSync('sudo', ['-n', 'podman', 'exec', C, 'ffmpeg', '-y', '-loglevel', 'error', '-framerate', String(FPS),
      '-i', `${CD}/f%04d.jpg`, '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '20', '-movflags', '+faststart', `${CD}/out.mp4`]);
    execFileSync('sudo', ['-n', 'podman', 'cp', `${C}:${CD}/out.mp4`, path.join(OUT, 'supporters-ad.mp4')]);
    execFileSync('sudo', ['-n', 'podman', 'exec', C, 'rm', '-rf', CD]);
    fs.rmSync(dir, { recursive: true, force: true });
    console.log('→ supporters-ad.mp4');
  }
  await browser.close();
})();
