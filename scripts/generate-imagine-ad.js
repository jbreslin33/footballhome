// scripts/generate-imagine-ad.js
// The supporters' "Imagine it" ad card — the second proposed supporters' ad, to compare with the Keepers'
// neighbourhood one (James 12/01: "imagine the club you support because of your work is playing in the US Open
// Cup vs a pro team in the heart of Philadlephia at the historic Lighthosue field" · "we want to evoke emotion?" ·
// "to paint a picture?" · "build both prposes ads and we can compare").
//
// The picture: a night match seen from behind the goal at Front & Erie — floodlights, the pitch running away,
// the end behind the goal packed with silhouettes, scarves up, a flare or two of gold.  The history line is the
// proof (Man United here in 1952, the 1952 Inquirer clipping on /exhibit/lighthouse-in-the-papers.html).
// Flat silhouettes, club blue / gold, same family as generate-keepers-badge.js.
//
// Usage: node scripts/generate-imagine-ad.js  →  frontend/images/posts/supporters-{imagine,here-before,your-end,people}-ad.png (1080²); --only=<file> for one
const puppeteer = require('puppeteer');
const path = require('path');
const OUT = path.resolve(__dirname, '..', 'frontend', 'images', 'posts');

const NAVY = '#0b1f5c', GOLD = '#f5d442', INK = '#050b1e', LIGHT = '#fff3c4';

// Fixed pseudo-random so the card is the same every run.
let seed = 11;
const rnd = () => (seed = (seed * 9301 + 49297) % 233280) / 233280;

// A floodlight pylon: mast from (x, base) up to a lamp bank at height top, with its cone of light.
function pylon(x, base, top, lean) {
  const lampW = 70, lampH = 34, lx = x + lean;
  let lamps = '';
  for (let r = 0; r < 3; r++) for (let c = 0; c < 6; c++)
    lamps += `<circle cx="${lx - lampW / 2 + 7 + c * 11.2}" cy="${top + 6 + r * 11}" r="4.2" fill="${LIGHT}"/>`;
  return `
    <polygon points="${lx},${top + lampH / 2} ${lx - 520},1080 ${lx + 520},1080" fill="url(#cone)" opacity="0.55"/>
    <circle cx="${lx}" cy="${top + lampH / 2}" r="150" fill="url(#halo)"/>
    <polygon points="${x - 7},${base} ${x + 7},${base} ${lx + 4},${top + lampH} ${lx - 4},${top + lampH}" fill="${INK}"/>
    <rect x="${lx - lampW / 2}" y="${top}" width="${lampW}" height="${lampH}" rx="3" fill="${INK}"/>${lamps}`;
}

// The end behind the goal: rows of heads and shoulders, some arms up, some scarves held high.
function crowd() {
  let out = '';
  const rows = [[700, 15, 0.55], [728, 17, 0.7], [758, 19, 0.85], [790, 22, 1]];
  for (const [y, r, shade] of rows) {
    const fill = shade < 1 ? `rgba(5,11,30,${0.6 + shade * 0.4})` : INK;
    for (let x = -10; x < 1100; x += r * 1.7 + rnd() * 6) {
      const h = y + (rnd() - 0.5) * 8;
      out += `<circle cx="${x.toFixed(1)}" cy="${(h - r * 1.4).toFixed(1)}" r="${(r * 0.62).toFixed(1)}" fill="${fill}"/>`;
      out += `<path d="M${(x - r).toFixed(1)},${(h + 60).toFixed(1)} L${(x - r * 0.9).toFixed(1)},${(h - r * 0.55).toFixed(1)} Q${x.toFixed(1)},${(h - r * 1.05).toFixed(1)} ${(x + r * 0.9).toFixed(1)},${(h - r * 0.55).toFixed(1)} L${(x + r).toFixed(1)},${(h + 60).toFixed(1)} Z" fill="${fill}"/>`;
      const roll = rnd();
      if (roll < 0.22) {        // arm up
        const side = rnd() < 0.5 ? -1 : 1;
        out += `<path d="M${(x + side * r * 0.7).toFixed(1)},${(h - r * 0.4).toFixed(1)} L${(x + side * r * 1.1).toFixed(1)},${(h - r * 3.1).toFixed(1)}" stroke="${fill}" stroke-width="${(r * 0.42).toFixed(1)}" stroke-linecap="round"/>`;
      } else if (roll < 0.34 && shade === 1) {   // scarf held high between two hands
        const w = r * 3.2, sy = h - r * 3.3;
        out += `<path d="M${(x - r * 0.8).toFixed(1)},${(h - r * 0.4).toFixed(1)} L${(x - w / 2).toFixed(1)},${sy.toFixed(1)} M${(x + r * 0.8).toFixed(1)},${(h - r * 0.4).toFixed(1)} L${(x + w / 2).toFixed(1)},${sy.toFixed(1)}" stroke="${fill}" stroke-width="${(r * 0.38).toFixed(1)}" stroke-linecap="round"/>`;
        out += `<rect x="${(x - w / 2).toFixed(1)}" y="${(sy - 6).toFixed(1)}" width="${w.toFixed(1)}" height="12" fill="${GOLD}"/>`;
        out += `<rect x="${(x - w / 6).toFixed(1)}" y="${(sy - 6).toFixed(1)}" width="${(w / 3).toFixed(1)}" height="12" fill="${NAVY}"/>`;
      }
    }
  }
  return out;
}

const CROWD = crowd();


// Then and now (James 12/01 "every generation since 1893 kept this club going. --i like that" · "i like the theme of it
// happend here" · "the grapich and text on grapic nneds to catch"): the same field drawn twice, the left fading to an old
// photograph's sepia (1952), the right tonight in colour; dropped 34 px so the line can sit big in the sky.
function thenAndNow(scene) {
  return `<g transform="translate(0,34)"><g mask="url(#then)"><g filter="url(#sepia)" opacity="0.9">${scene}</g></g><g mask="url(#now)">${scene}</g></g>`;
}
function generationsText(v) {
  // The history in five numbers (James 12/01 "we need to quickly tell the history of the club … 7 US Soccer hall of
  // famers. x world cup players, 5 national u19 championships etc"): counts as the history exhibit gives them
  // (frontend/exhibit/lighthouse-history.html) + the 1952 Inquirer clipping.
  const STATS = [['7', 'HALL OF', 'FAMERS'], ['5', 'NATIONAL', 'U-19 TITLES'], ['2', 'WORLD CUP', 'PLAYERS'],
                 ['4', 'U.S.', 'OLYMPIANS'], ['1952', 'MAN UNITED', 'PLAYED HERE'],
                 // James 12/01 "add uhrik truckers pro team used lh as home field" (ASL champions, 1955 clipping)
                 ['PRO', 'UHRIK TRUCKERS\u2019', 'HOME FIELD']];
  const W = 1080 / STATS.length;
  const cells = STATS.map(([n, a, b], i) => {
    const x = W * i + W / 2;
    return `<text x="${x}" y="866" font-size="${n.length > 2 ? 46 : 66}" font-weight="700" fill="${GOLD}">${n}</text>
      <text x="${x}" y="892" font-size="15" font-weight="700" letter-spacing="0.5">${a}</text>
      <text x="${x}" y="911" font-size="15" font-weight="700" letter-spacing="0.5">${b}</text>`
      + (i ? `<rect x="${W * i - 1}" y="816" width="2" height="104" fill="${GOLD}" opacity="0.5"/>` : '');
  }).join('');
  return `<g font-family="Liberation Sans, Arial, sans-serif" text-anchor="middle" fill="#fff">
    <text x="540" y="104" font-size="70" font-weight="700" letter-spacing="3">EVERY GENERATION</text>
    <text x="540" y="232" font-size="134" font-weight="700" letter-spacing="4" fill="${GOLD}">SINCE 1893</text>
    <text x="540" y="306" font-size="60" font-weight="700" letter-spacing="2">KEPT THIS CLUB GOING.</text>
    <rect x="0" y="804" width="1080" height="126" fill="${NAVY}" opacity="0.94"/>
    <rect x="0" y="804" width="1080" height="4" fill="${GOLD}"/><rect x="0" y="926" width="1080" height="4" fill="${GOLD}"/>
    ${cells}
    <text x="540" y="966" font-size="26" font-weight="700" letter-spacing="3">IT HAPPENED HERE. NOW IT\u2019S YOUR TURN.</text>
    <rect x="210" y="984" width="660" height="60" rx="30" fill="${GOLD}"/>
    <text x="540" y="1024" font-size="27" font-weight="700" letter-spacing="2" fill="#0a1628">FIRST MEETING · SAT JAN 9 · THE BARN</text>
  </g>`;
}

function card(v) {
  const scene = `
  <!-- the pitch, running away from the end -->
  <polygon points="250,470 830,470 1180,700 -100,700" fill="url(#grass)"/>
  <g stroke="#e9f2e9" stroke-width="3" fill="none" opacity="0.75">
    <path d="M250,470 L830,470"/><path d="M-100,700 L250,470"/><path d="M1180,700 L830,470"/>
    <path d="M390,470 L360,520 L720,520 L690,470"/>
    <path d="M150,620 L930,620"/>
    <ellipse cx="540" cy="582" rx="120" ry="26"/>
  </g>
  <!-- the far goal, small; players as dots of white and blue -->
  <rect x="512" y="452" width="56" height="18" fill="none" stroke="#fff" stroke-width="3"/>
  ${[[430, 540, '#fff'], [600, 560, '#fff'], [505, 600, NAVY], [680, 520, NAVY], [360, 600, '#fff'], [760, 600, NAVY], [540, 505, '#fff']]
    .map(([x, y, c]) => `<rect x="${x - 4}" y="${y - 22}" width="8" height="22" rx="3" fill="${c}" stroke="${INK}" stroke-width="1"/><circle cx="${x}" cy="${y - 27}" r="4.5" fill="${c}" stroke="${INK}" stroke-width="1"/>`).join('')}
  <circle cx="575" cy="575" r="4" fill="#fff"/>
  ${pylon(80, 700, 170, 6)}${pylon(1000, 700, 170, -6)}${pylon(330, 470, 300, 0)}${pylon(750, 470, 300, 0)}
  <!-- two gold flares in the end -->
  <circle cx="190" cy="660" r="70" fill="url(#flare)"/><circle cx="905" cy="650" r="60" fill="url(#flare)"/>
  <g>${CROWD}</g>
`;
  return `<svg xmlns="http://www.w3.org/2000/svg" width="1080" height="1080" viewBox="0 0 1080 1080">
  <defs>
    <linearGradient id="sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#030816"/><stop offset="0.55" stop-color="#0d2457"/><stop offset="1" stop-color="#1b3c86"/></linearGradient>
    <linearGradient id="grass" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1f5a33"/><stop offset="1" stop-color="#0d2d1a"/></linearGradient>
    <linearGradient id="cone" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="${LIGHT}" stop-opacity="0.35"/><stop offset="1" stop-color="${LIGHT}" stop-opacity="0"/></linearGradient>
    <radialGradient id="halo"><stop offset="0" stop-color="${LIGHT}" stop-opacity="0.9"/><stop offset="0.25" stop-color="${LIGHT}" stop-opacity="0.35"/><stop offset="1" stop-color="${LIGHT}" stop-opacity="0"/></radialGradient>
    <radialGradient id="flare"><stop offset="0" stop-color="#fff" stop-opacity="1"/><stop offset="0.2" stop-color="${GOLD}" stop-opacity="0.9"/><stop offset="1" stop-color="#ff8a1e" stop-opacity="0"/></radialGradient>
    <filter id="sepia"><feColorMatrix type="matrix" values="0.39 0.77 0.19 0 0.04  0.35 0.69 0.17 0 0.02  0.27 0.53 0.13 0 0  0 0 0 1 0"/></filter>
    <linearGradient id="thenG" x1="0" y1="0" x2="1" y2="0"><stop offset="0.38" stop-color="#fff"/><stop offset="0.62" stop-color="#000"/></linearGradient>
    <linearGradient id="nowG" x1="0" y1="0" x2="1" y2="0"><stop offset="0.38" stop-color="#000"/><stop offset="0.62" stop-color="#fff"/></linearGradient>
    <mask id="then" maskUnits="userSpaceOnUse" x="0" y="0" width="1080" height="1080"><rect width="1080" height="1080" fill="url(#thenG)"/></mask>
    <mask id="now" maskUnits="userSpaceOnUse" x="0" y="0" width="1080" height="1080"><rect width="1080" height="1080" fill="url(#nowG)"/></mask>
    <linearGradient id="fade" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#050b1e" stop-opacity="0"/><stop offset="1" stop-color="#050b1e" stop-opacity="0.92"/></linearGradient>
  </defs>
  <rect width="1080" height="1080" fill="url(#sky)"/>
  ${v.layout === 'generations' ? thenAndNow(scene) : scene}
  <rect x="0" y="660" width="1080" height="420" fill="url(#fade)"/>
  ${v.layout === 'generations' ? generationsText(v) : `
  <g font-family="Liberation Sans, Arial, sans-serif" text-anchor="middle" fill="#fff">
    <text x="540" y="96" font-size="24" font-weight="700" letter-spacing="7" fill="${GOLD}">${v.top || 'LIGHTHOUSE FIELD · FRONT &amp; ERIE · SINCE 1893'}</text>
    <text x="540" y="862" font-size="${v.size}" font-weight="700" letter-spacing="2">${v.headline}</text>
    <text x="540" y="914" font-size="30" font-weight="700" letter-spacing="3" fill="${GOLD}">${v.sub}</text>
    <text x="540" y="954" font-size="21" font-weight="700" letter-spacing="2" opacity="0.85">${v.proof}</text>
    <rect x="210" y="984" width="660" height="60" rx="30" fill="${GOLD}"/>
    <text x="540" y="1024" font-size="27" font-weight="700" letter-spacing="2" fill="#0a1628">FIRST MEETING · SAT JAN 9 · THE BARN</text>
  </g>
`}
  <rect width="1080" height="12" fill="${GOLD}"/><rect y="1068" width="1080" height="12" fill="${GOLD}"/>
</svg>`;
}

// The match-night scene's ads (James 12/01 "need both ads and maybe more as proposasl so we can pick best one" ·
// "so maybe take a bunch of shots lol").  Each = an ad_drafts row / create-ad.js key; caption in message_templates.
const VARIANTS = [
  { file: 'supporters-generations-ad.png', layout: 'generations' },
  { file: 'supporters-imagine-ad.png', size: 118, headline: 'IMAGINE IT.',
    sub: 'LIGHTHOUSE vs. A PRO CLUB · U.S. OPEN CUP', proof: 'MANCHESTER UNITED PLAYED HERE IN 1952' },
  { file: 'supporters-here-before-ad.png', size: 92, headline: 'IT HAPPENED HERE.',
    sub: 'MAN UNITED 1952 · THE UHRIK TRUCKERS\u2019 HOME', proof: '5 NATIONAL TITLES · OLYMPIANS · WORLD CUP · 7 HALL OF FAMERS' },
  { file: 'supporters-your-end-ad.png', size: 110, headline: 'YOUR END.',
    sub: 'STAND BEHIND THE GOAL · SING · BUILD IT', proof: 'A SUPPORTERS\u2019 GROUP FOR AMERICA\u2019S OLDEST ACTIVE CLUB' },
  // James 12/03: "supporters gropu ad. a club is the people. lighthouse is 129 years old. we are lookikng for
  // poeple who want to be part of someing special" (129 → 133 years, "yes 133 lol", mig 5311) · "eveyr club hits good and hard times. its the people that make
  // the diff" (mig 5306) · "lh is 129 yhears old but it is not a museum piece. Its land has hosted pro teams and Man
  // united. It has raised on its land 7 us soccer hall of famers etc.  it is a living breathing club of people" (mig 5307).  Own top line: 129 years, so no "SINCE 1893".
  { file: 'supporters-people-ad.png', size: 78, headline: 'A CLUB IS ITS PEOPLE.',
    top: 'LIGHTHOUSE FIELD · FRONT &amp; ERIE · PHILADELPHIA',
    sub: '133 YEARS OLD · NOT A MUSEUM PIECE', proof: 'MAN UNITED 1952 · PRO TEAMS · 7 HALL OF FAMERS RAISED HERE' },
];
// --only=<file> renders just that card (the rest stay byte-for-byte as committed).
const ONLY = (process.argv.find(a => a.startsWith('--only=')) || '').slice(7);

(async () => {
  const browser = await puppeteer.launch({ args: ['--no-sandbox'] });
  const p = await browser.newPage();
  await p.setViewport({ width: 1080, height: 1080 });
  for (const v of VARIANTS.filter(x => !ONLY || x.file === ONLY)) {
    await p.setContent(`<!doctype html><html><head><meta charset="utf-8"><style>html,body{margin:0;width:1080px;height:1080px;overflow:hidden;background:#050b1e}</style></head><body>${card(v)}</body></html>`);
    await p.screenshot({ path: path.join(OUT, v.file) });
    console.log('→ ' + v.file);
  }
  await browser.close();
})();
