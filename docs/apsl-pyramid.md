# #apsl — the APSL pyramid (mig 819)

Owner 2026-10-29: "i want to build an apsl pyramid. with multiple views with
its feeder leagues and standings live … we want to show how big the apsl and
feeder system is. show keep club/team totals too."

## Public (mig 870)

Owner 2026-10-30: "make it public u can leave staff and rosters". Share
`https://footballhome.org/#apsl-pyramid`: no login, every view, club cards
with staff and rosters.

- `GET /api/pyramid`, `/territory` and `/club` answer anyone. `/roots` (the
  picker tile's crest) still needs a login.
- Club admins only: the ✏️ editors (`POST /zone-rules`, `POST /club`) and ⟳
  (`?refresh=1` re-reads every league site; anyone else's is ignored). The
  page hides them with `.ap-readonly`; a visitor gets no ← either.
- Logged out, `MessageCopy` loads from `/api/public/program-copy`, which
  serves `is_public` rows only. **A new `apsl_pyramid` row must be
  `is_public = true`, or its label is blank for visitors.**
- A visitor opening a card can trigger a team-page read through the scraper
  proxy, as a login could: at most once a day per team (`teamPeople`).
- The route is in `routePublic` (`app.js`) for logged-out visitors; signed
  in, `start()` opens it as a normal screen. The tiles on `#role-selection`
  and `#apsl` are still admin only.

## Map underneath (mig 871)

Owner 2026-10-30: "the map is pretty bare can we have option of satelite
etc". `pyramid_map_layers` = a row per map, pills in the USA map's key HUD,
the viewer's pick remembered in the browser: Dark (OpenStreetMap darkened in
CSS, `darken`), Streets (OpenStreetMap), Satellite (Esri World Imagery, with
Esri's place names as `overlay_url`), Terrain (OpenTopoMap). New map = a new
row. The tiles are free, no key, and their servers' terms apply: each row
carries the credit Leaflet shows, and OpenStreetMap's policy is against
heavy traffic.

## Tree

`pyramid_competitions` — APSL (root, `slug = 'apsl'`) → its conferences
(tier 1) → the **Affiliates – Tier 2** leagues listed at
apslsoccer.com/APSL/Affilates/ (tier 2). `parent_id` = what a node feeds.
The affiliates page does not say which conference each feeds; the parent was
read off the affiliate's region (CASA PA/NJ → Delaware River, Cosmo + LISFL →
Metropolitan, CASA MA → Mayflower, MMSL → Mid-Atlantic, MIPSL → Mitten,
ADASL → Terminus). Since mig 864 it is read off where the teams play
(owner: "use home field to infer what conference"): `pyramid_feeder_conference_votes`
— each feeder team at a located ground votes for its conference by drive
time from its ground to the official centre model's points
(`pyramid_team_nearest_conference`; since mig 1303 — it was the nearest APSL
team's ground, which the owner banned 11/11: "never use the feels good
measure again"); a feeder votes only when half its teams are located.
Parent = the top vote (not the four CASA Select regions, which the owner
named as Delaware River feeders); the top table also links into any
conference a fifth of its teams vote for (Central Jersey Liga 1 →
Metropolitan, 6 of 19 on 11/12). The 11/12 re-run changed no parent or link. Constitution, Trinity and Mid-Atlantic's Old
Dominion side list no affiliate. States: `pyramid_competition_states`.

## Live tables

`pyramid_sources` — where each league publishes, and in what shape:

| system | league(s) | read by |
|---|---|---|
| `teampass_json` | APSL (3841, every conference), Cosmo (3840) | backend, scraper proxy |
| `teampass_tables` | ADASL `/adasl/Tables/` | backend, scraper proxy |
| `demosphere` | LISFL (data rides in the page as JSON; URL carries the season) | backend |
| `sportsengine` | CASA Select Philadelphia, Lancaster, North Jersey, Central Jersey (mig 823); CASA MA (mig 862: "Open 11v11 Divisions", 1 Primera … 5 Quinta, Primera → Mayflower); MMSL (mig 920: Fall 2026, Baltimore Metro + Capital Beltway → Mid-Atlantic; the feed's "Captial Beltway" is fixed by a `pyramid_division_names` row) — standings computed from each season's games; the program id is the season page's `tab_schedule?page_node_id=` program, new each season | backend |
| `root_soccer` | MIPSL — rows stream in lazy Next.js chunks, browser only | `scripts/pyramid-chrome-sync.js` (timer Mon + Tue 6 AM) |

APSL's one feed covers all conferences: `pyramid_feed_divisions` maps the
feed's division ids to conference nodes (Mid-Atlantic = Chesapeake + Old
Dominion). An unmapped division hangs under the root — the cups.

Both writers go through **`fh_pyramid_load(source_id, divisions jsonb)`**:
upsert, retire what the read no longer lists, link clubs, stamp the source.
A read with no teams raises, so a broken parse never wipes a table.

Once a week (mig 865; owner: "would that get us blocked lol … 1x per week
on mondays … if we don't get them all then try again tuesday"). On every
`GET /api/pyramid` the backend reads the sources `fh_pyramid_source_due()`
says are due: no good read since the week began (`pyramid_refresh_policy`:
Monday, America/New_York) and either no try yet this week or a try left
(`attempts_per_week` 2) and none today. So Monday's first page open reads
everything; a failure tries again the next day; then it waits for Monday.
A trigger counts tries (`week_of` / `week_tries`) whoever reads.
`?refresh=1` (and the script's `--all`) re-reads all.

## Counting

- **Teams** = live team rows in counted tables.
- **Clubs** = distinct `pyramid_clubs`, matched across leagues by
  `fh_pyramid_name_key()` ("Peachtree FC II" in ADASL = "Peachtree FC" in
  Terminus), and to our `clubs` row (or a `club_aliases` alias) when the key
  matches. Approximate by nature: a club spelled differently in two leagues
  counts twice.
- Not counted: the root's own tables (APSL cups — those teams are already in
  their conferences), and any division named in the source's
  `uncounted_divisions` (MIPSL's "APSL" table = the Mitten clubs).
- **Leagues** = APSL + affiliates. **States** = distinct states in the tree.

These tables are deliberately separate from `teams` (rosters, boards,
RSVPs) — the old `standings` table stays the scraper-era APSL table.

## Flow chart (mig 823)

Owner 2026-10-29: "i want the conference shown in a container with
relegation and playoff spots in red and green. then under it are the feeder
leagues connected by arrows like a flow chart."

- The unit is a **table**. `pyramid_links` (mig 827, was `pyramid_flows`):
  ONE row per link between an upper level (a conference, or a table) and a
  lower table, keyed by source + table name (names survive a new season,
  feed ids don't). A link carries both directions — `promotes` (up) and
  `relegates` (down). Delaware River has four links below it, so it
  relegates one-to-many; North Jersey Liga 1 links into Delaware River AND
  Metropolitan. No link above = nothing to promote into (every APSL
  conference today).
- `pyramid_zone_kinds` (mig 827): what a zone IS — label, colour, and
  `moves` up / down / NULL (APSL playoff spots go to the national playoffs,
  not another table). A kind a feed introduces is recorded with the feed's
  label + colour, moving nowhere until a row says otherwise.
- `pyramid_zone_moves` (view): where each zone's teams go — up-zones up the
  table's promoting links, down-zones down every relegating link. The page's
  row tooltip reads it ("Relegation → CASA Central Jersey · Liga 1, …").
- `pyramid_zone_rules` (mig 828): DEFAULT spots for every table (owner:
  "that should be default for all divisions conferences etc. but then those
  that differ we can edit over time") — down: 12th relegation, 11th
  relegation playoff (a spot past the table's end doesn't exist); up (any
  table with a promoting link): 1st auto promotion, 2nd–5th promotion
  playoff (mig 834, owner: "do same for all feeders all over" — mig 828's
  feeder-count split dropped). A row
  naming a table OVERRIDES that direction for it; kind NULL = none that way.
  `pyramid_zones_effective` = rule zones + the source's marks for what the
  rules don't decide (APSL's playoff places). Edited on the page: ✏️ on any
  table → Default / None / This table's own, per direction →
  `POST /api/pyramid/zone-rules` (club admins).
- Group splits come from the feed's `teams[].conference` — Delaware River
  A/B, Cosmo Division 2 A/B — and links name the group tables.
- `pyramid_division_zones` = coloured places per table, as the source states
  them. APSL's feed carries the league office's marks (`promotion_rules`,
  current season): playoff (green), relegation playoff (light red),
  relegation (red). A TeamPass conference played in groups (Delaware River
  A/B, `teams[].conference`) becomes one table per group, `ext_id`
  `817:Group A`. CASA/feeder zones: none yet (no source states them).
- Page (`frontend/js/screens/apsl-pyramid.js`): pills — All + one per
  conference, each toggles. ONE chart: the conferences side by side on the
  top row (order = `pyramid_competitions.sort_order`), each feeder level in
  the rows below under the conference it feeds; a shared table sits once
  with a link to each. Arrows = an SVG overlay measured from the laid-out
  boxes: head up = promotes, head down = relegates.

Rule directions (mig 835): `up`, `down`, and `stay` (places whose teams
don't move to another table — a playoff). `applies_to` picks the tables a
default is for: `all` (down: 11th relegation playoff, 12th relegation),
`feeder` (has a promoting link up: 1st auto promotion, 2nd–5th promotion
playoff) or `top` (nothing above — the APSL conferences: 1st–4th playoff).
`expires_on` (mig 836) ends a row after a date: Delaware River Group A / B
2026/27 only — 1st–2nd playoff, 7th relegation playoff, 8th relegation.
The ✏️ editor has all three sections; an edit keeps the rows' expiry.

Route (mig 833, another session): `#apsl` is the APSL hub; the pyramid is
`#apsl-pyramid` (hub tile "Pyramid & tables").

Colours (mig 832, owner): auto promotion green, any promotion playoff
yellow, relegation playoff orange, relegation red, everything else white —
`pyramid_zone_kinds.color`; a kind a feed introduces comes in white.

Header + picker tile carry the root league's crest (`organizations.logo_url`
via `competitions[].logo_url` and `GET /api/pyramid/roots`). View pills:
Flow chart (built) · USA map · Club pathway · Standings · Growth by season
(greyed until built — `views[].built` in the screen).

## Full screen + HUDs (mig 859)

Owner: "all screens should be full screen with all writing etc in a hud …
the huds should be collapsable." The page is a full-window stage
(`.ap-stage`, over the app bar); ⛶ in the main HUD takes the whole stage
into the browser's full screen, every view. The main HUD (← back, crest,
title, ⟳, ⛶, totals, view + conference pills) floats top-centre; each view's
writing is a HUD panel made by `screen.hud(key, title, body, pos)` — flow
legend, presentation toolbar, map key, conference stats. ▾ / ▸ collapses any
HUD to its title, remembered (`localStorage apsl-hud-<key>`). Canvas views
(map, presentation — `fill: true`) fill the stage edge to edge; the others
scroll under the HUDs. The map's zoom moved bottom-right; bubbles and names
keep clear of every HUD; the conference overlay starts under the main HUD.

## Views draw from ONE model (mig 842)

Owner 2026-10-29: "make sure they all draw from same source these are just
views."  `js/lib/pyramid-model.js` (`PyramidModel`) is built once from
`GET /api/pyramid` and owns everything derived: the layout (conference
columns, feeder levels, which table sits where), the links/arrows, zones and
their colours, counts, titles, and where a zone's teams go (`moveTargets`).
Views only draw it:

- `js/components/pyramid-flow-view.js` — `PyramidFlowView`, the flow chart.
- `js/components/pyramid-present-view.js` — `PyramidPresentView`, Prezi-style:
  the SAME chart (`flow.chartHtml`) on a zoomable stage. Click a box → fly to
  it; click a coloured row → follow it to where those teams go; wheel/pinch
  zoom, drag pan; ◀ ▶ / Play tour = overview, then each conference and its
  feeder levels in the model's order; full screen; far out = zone bands only.
- `js/components/pyramid-map-view.js` — `PyramidMapView` (mig 844): a dark US
  map (Leaflet 1.9.4 vendored in `frontend/vendor/leaflet/`, SRI-checked,
  loaded only when the view opens; OpenStreetMap tiles darkened in CSS) with
  a dot per club at its home ground — blue = has an APSL team, teal =
  feeder-only; a club whose league publishes no address sits at its
  league's point, dimmed + dashed. A label per conference: tap it → fly
  there, and that conference's chart (the same `flow.chartHtml`) appears
  under the map. Nothing covers anything (owner: "use arrows to bubble as
  its covering each other up … auto adjust so its all visible"): after every
  zoom/pan `_relayout()` places each conference bubble in the first free
  slot on a ring of candidates around its spot (never over another bubble or
  the zoom buttons; an off-screen conference sits on the edge in its
  direction) with a leader line + ring back to the spot; dots sharing one
  point fan out in a ring. Mig 850 (owner: "map full screen and the data as
  hud … overlay over map … transparency … slider"): the map fills the page
  (⛶ = browser full screen of `.mp-stage`, HUD and overlay included); the
  totals, dot legend, hint and located count float as a HUD; a conference
  opens its chart as an overlay (`.mp-ov`) with a see-through slider
  (remembered, `apsl-pyramid-map-ov`), ✕ / Esc to close; the fly-to frames
  the clubs in the part of the map the overlay leaves uncovered; bubbles
  keep clear of the HUD and the overlay. Club names beside the dots from
  zoom 7 (always for the picked conference), each on a free side of its dot
  or hidden (picked conference first, then APSL, then feeders). The picked
  conference's territory (mig 852, owner: "its really based on metro size
  … pretend your making the conferences from scratch based off population
  and distance"): COUNTIES — since mig 1303 a county belongs to the
  conference the official centre model's Current plan gives it
  (`pyramid_county_conference` reads the `pyramid_model_counties` snapshot:
  drive time from the conference centre, the same map the borders come
  from); a county outside every conference is open ground.
  `pyramid_county_overrides` sets one by hand. (Migs 852–1302 used the
  nearest APSL team's ground within `reach_km` — retired.) `GET /api/pyramid/territory?conf=` returns the counties as
  GeoJSON (drawn tinted, only the OUTER border outlined — an edge two of its
  counties share is inside), the population inside, and Sunday drive times
  (OSRM table — free-flow, no traffic — among the conference's APSL teams'
  grounds: the furthest pair, the average over every pair and the median
  (mig 854); cached per team set in `pyramid_conference_travel`). HUD chip
  top-left.

  County data (not in git): `scripts/pyramid-counties-load.py` reads the
  Census county shapes (plotly's geojson-counties-fips.json) + Census
  county population estimates (co-est2023-alldata.csv) and upserts
  `pyramid_counties` — re-run when a new estimate year lands.
- `js/components/pyramid-path-view.js` — `PyramidPathView` (mig 845): pick a
  club (search box over the model's clubs); each of its teams' routes up the
  promoting links (`PyramidModel.upRoutes` / `routeSteps`) drawn top-down with
  the flow chart's tables, the club's rows outlined; two ways up = two routes
  side by side; "N step(s) up to the APSL". The pick is remembered.
- `js/components/pyramid-tables-view.js` — `PyramidTablesView` (mig 846):
  every table in the flow chart's order with full columns (the shared
  `tableHtml`, `opts.full`), then each conference's leagues' unlinked tables
  ("other tables"), then the root's cups; a find box narrows to a team's
  tables and marks its rows.
- `js/components/pyramid-growth-view.js` — `PyramidGrowthView` (mig 847):
  APSL sides by season, stacked by conference (the dataviz skill's
  eight-slot categorical set, validated on the app's dark surface #111827,
  colour fixed by conference order; former conferences fold into one grey
  series), a numbers table, then other leagues' seasons (Cosmo).

### Main cities (mig 860)

Owner: "all of the conferences have a city as its center of mass … border
that city and show how many teams … in the city proper … collar counties
… further removed." `pyramid_main_cities` (per conference: name, the
OpenStreetMap query for its city-limits boundary — fetched once into
`geometry` by `PyramidSync::cityOutline` — and `core_fips`, the county or
counties it sits in: Boston/Suffolk, Hartford, Philadelphia, New York/5
boroughs, Washington DC, Detroit/Wayne, Atlanta/Fulton+DeKalb, Dallas).
Collar = counties bordering a core county (`pyramid_county_neighbours`, from
the county shapes' shared vertices — the loader). `GET
/api/pyramid/territory` adds `city: {name, geometry, collar_fips, rings}`:
the conference's APSL teams inside the city limits / in a core or collar
county / further out (point-in-polygon, `PyramidSync::inside`). The map
outlines the city (cyan) and dashes the collar; the HUD line reads e.g.
"Philadelphia: 4 in the city · 7 in the collar counties · 5 further out"
(hover lists them).

Geocoding a ground: full address → the street without its house number
("2926-2968 South 10th St." fails as written) → town + zip. Town-level
points stack clubs on a town centre (a false 0m derby), so the street step
matters.

### The club card (mig 856)

Owner: "clubs need to be selectable on map or standings etc. and hud should
show info. rosters, home field etc … year established etc." One component
(`js/components/pyramid-club-card.js`) opened from every view: a team's name
in any table (`data-club` on the name cell — flow chart, presentation, club
pathway, standings) or a team's dot on the map (the card then sits in the
map's stage, so it comes along into full screen). `GET /api/pyramid/club?id=`
→ crest (`pyramid_clubs.logo_url`, from the TeamPass feed's clubs), year
established (`pyramid_clubs.founded` — no feed has it; ✏️ on the card →
`POST /api/pyramid/club`, club admins), and per live team its league ·
table, place, record, effective zone, home ground, staff and roster.
Staff + roster come from the team's page on the league's site
(`pyramid_sources.team_page`, TeamPass: APSL, Cosmo, ADASL), read by
`PyramidSync::teamPeople` only when a card opens and the copy is a day old
→ `pyramid_team_people`. Leagues without published rosters say so.

On the map (mig 866; owner: "we need to be able to select a club on the
map! … and it should show data in hud on that club"): a club is picked from
its dot (nearest within 16px), its name beside the dot, or a team in the
conference overlay's tables (`openClub` hands it to `PyramidMapView.pickClub`
while the map is showing). The picked club's dots ring yellow and its names
show in yellow at any zoom; the card renders inside the map's **Club** HUD
(left, under the Conference HUD, down to the map key). ✕ or Esc lets it go;
Esc again closes the conference.

### Seasons (mig 847)

TeamPass feeds serve any past season (`?season=<id>`, listed in
`standings.season_list`). `PyramidSync::storeSeasons` re-counts the current
season from the feed just read and fetches each past season ONCE on a
background thread → `fh_pyramid_season_load` → `pyramid_seasons` +
`pyramid_season_divisions` (teams + the feed's club ids, tied to a
competition by feed id or by name). A conference that no longer exists is an
inactive `pyramid_competitions` row (Northeast, 2022–24, split into Mayflower
+ Constitution). A conference's size per season = DISTINCT clubs (Fall +
Spring tables list the same sides); a league's teams = team entries.
APSL: 36 → 39 → 46 → 76 → 81 sides (2022/23 → 2026/27).

### Where teams play (migs 844, 855)

Owner: "use home field for teams of most common home field in there
schedule! oaklyn has 2 teams apsl and liga 1 and at diff sites for each."
A ground belongs to a TEAM: `pyramid_teams.venue_id` → `pyramid_venues`
(one row per address, geocoded once however many teams share it). The feeds
name it: TeamPass — the location of most games the team hosts (game → field
→ location); SportsEngine — its home games' address; Demosphere (LISFL) —
the field complex it hosts at most on its team page, the address from that
complex's page (`PyramidSync::demosphereGrounds`, background, one request a
second); refreshed every read.
`PyramidSync::geocodePending()` geocodes new venues on a background thread,
one Nominatim call a second (`CarpoolRouting::geocode`, public): the full
address, else its town + zip ('nominatim (town)'); a miss is stamped. A
league's point (`PyramidModel.compPoint`) = the middle of its teams'
grounds, else its geocoded region. Map: a dot per team at its ground (Oaklyn
APSL at Camden Athletic Complex, Oaklyn Liga 1 at Northeast High School);
territories + drive times use the APSL teams' grounds
(`pyramid_team_conference`). 10/29: 146 grounds, 144 placed; Trinity's
median drive is 0m because 6 of its 8 APSL teams share The Highlands School.

### Where clubs are (mig 844)

`pyramid_clubs.venue_name / venue_address` = the club's home ground as its
league's feed names it: TeamPass — the location of most games the team hosts
(game → field → location); SportsEngine — the address of its home games. The
first venue a club is given sticks. `PyramidSync::geocodePending()` geocodes
on a background thread after a refresh, one Nominatim call a second
(`CarpoolRouting::geocode`, made public): the full address, else its town +
zip (`geocode_note` 'nominatim (town)'); a miss is stamped and not re-asked
until the address changes. A league's point (`PyramidModel.compPoint`) = the
middle of its placed clubs, else its geocoded region. First run 10/29: 128
exact, 50 town, 2 misses (typos in the feed), 81 with no published address
(ADASL, LISFL, MIPSL leagues).

The screen (`apsl-pyramid.js`) holds the model, the conference + view pills
and the ✏️ editor; it never lays anything out itself.


### Centre models, measures and where they disagree (migs 1298, 1302, 1304, 1308)

Three places to measure a conference from (`pyramid_centre_models`): City
centre (official since mig 1308 — owner 11/13: "current would be drive
time … from center of city … that is standard prob but maybe not best"),
Metro average, Most people (official 1297–1307). `scripts/pyramid-pipeline.sh` builds
each model's whole map and `fh_pyramid_model_snapshot()` saves it in
`pyramid_model_*`; the map's ☰ "Measured from" pills switch between them,
other models' borders drawn faint.

Three ways to measure the distance (`pyramid_measures`, mig 1308, ☰
"Measure by" pills): Drive time (× the city's traffic factor, official),
Drive, no traffic, Straight line (people-weighted km over the measuring
points). The code is the border kind (`travel` / `plain` / `straight`):
every snapshot holds all three whole borders, so a measure switches with
no fetch. Both groups are radio buttons (11/13: one coloured map at a
time). "Also show" checkboxes (mig 1321, replacing the all-or-nothing
ghosts switch) draw any other centre's border on top as a thin white line
in its own dash, same measure — none ticked by default, ticks kept per
browser (`fh.pyramid.overlay`); and the shaded counties are where the picked measure gives a
different conference than Drive time. Before mig 1308 the no-traffic line
was always drawn beside the traffic one, and only where they parted.
`pyramid-fine-borders.py` traces all three (straight needs no OSRM),
`pyramid-sea-borders.py` carries all three to the water (straight ends meet
straight lines only). Club assignments, outlier lines, the
county tint and feeder votes follow the official model only (migs 1302,
1303).

"Where the models disagree" (mig 1304, ☰ under the pills,
`GET /api/pyramid/model-diff`, fetched once when ☰ first shows it): the
counties and people that change conference between models on the plan on
screen (`pyramid_model_county_diff`), then each feeder club whose
conference depends on the model (`pyramid_model_team_scores`: weighted
drive × traffic factor from its ground to each model's saved points),
one line per model and the official model's margin over the runner-up.
Tap a club → fly to it. 11/12: 6 of 201 feeder clubs, all central/shore
New Jersey; Bulldogs SC is Delaware River on Most people by 0.3 min
(Metropolitan on the other two: NY's densest spot is in Queens, further
from New Jersey than Times Square).

## World pyramids (#pyramid/<country>, migs 5216–5218, 5260)

`scripts/pyramid-world/run.sh` rebuilds them (public Wikipedia data, rerunnable):

1. `load.py` — every country's tiers from "List of association football competitions" (1–3 levels for most).
2. `ncaa.py` — the NCAA pyramid (D1 = US level 4).
3. `deepen.py` — each country's own "<X> football league system" article (list in `ARTICLES`). Reads every
   wikitable whose first column is a level number (rowspans/colspans spread; history tables with one column per era
   skipped; a cell listing many "League – N clubs" entries split into leagues). Where an article has more levels
   than the list's rows, the levels it covers are replaced and `world_pyramid_leagues.source_url` = the article; the
   page credits it under the stack. 12/02 first run: 63 country pyramids deeper (England 20 levels, Ireland 15,
   New Zealand 15, India 11 …). Countries with no article keep the list's levels — many really have only 2–3.
4. `clubs.py` (mig 5270) — every club a country's one club list names → `world_pyramid_clubs`, tied to its league
   row by name (`fh_norm_league`, then most distinctive words shared, same level). England: "List of football
   clubs in England" = levels 1–10, 1,109 clubs (1,107 tied). The page's Clubs pill lists them by level → league with
   a search; levels the list mostly misses are summed ("about N more clubs in M leagues").

The 🌍 picker also lists the USA's own leagues (world_pyramids usa-mls … usa-lfc, no world leagues): picking one opens
that league's 3D pyramid (#pyramid/mls …).
