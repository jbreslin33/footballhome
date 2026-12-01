# A rating for every action

> "there needs to be way more ratings … we are more ambitious [than Football Manager]" · "all ratings need to also work in
> engine" · "every action a player can do needs a rating" · "all diff types of passes and dribbles etc" · "headers diff
> types" · "this also serves as blueprint to our players as to what to learn and improve" · "we may over time add or take
> away items" · "remember we are building a taxonomy and then putting that into c++ engine" — owner, 2026-11-30

The body layer of the player's brain (game/CONCEPTS.md "The player's brain"): what he CAN do, which caps every answer his
other layers offer. One rule above all: **no rating exists only as a label** — a rating ships when the engine action it
scales works.

## The catalogue IS the technique tree

`game_techniques` (family → group → technique, from the coaching books; 251 nodes) is the list of every action a player can
do. Items come and go by migration; anything measured or rated on a node is inherited by its children until they are
measured themselves. Seen on #football-taxonomy → 🦶 Techniques (a sheet per technique: DB row, real numbers, our engine's
numbers, engine status, the C++ at that line).

| table | what |
|---|---|
| `game_technique_real` | the REAL numbers: a team-match and how often it comes off, StatsBomb PL 2015/16, on the node the source tells apart |
| `game_technique_engine` | what our engine does today: yes / partial / no, file:line (`game/scripts/technique_engine_map.tsv`) |
| `game_technique_ours` | OUR engine's numbers from the harness (`compare_techniques.py --sql`), with a note where the cut still differs |
| `game_demo_player_techniques` | each squad player's real rating per technique (1-99) |

## The five steps

1. **R1 — catalogue + real numbers.** `game/scripts/benchmarks_statsbomb_techniques.py` (380 matches, 1.3 M events → 43
   measured techniques, 548 players); `gen_technique_real.py` attaches them and the engine map. Seven techniques the data
   measures were added (aerial duel, standing / diving save, corner delivery, direct free kick, penalty, backheel finish).
2. **R2 — the engine names what it does.** `World::actionLog()` records every executed action (kick, throw, header, tackle,
   receive, interception, block, save) as plain facts, record only; `ai/concepts/TechniqueOf` names each as a technique code
   with the same rules as the real-data script; `game/scripts/check_techniques.sh` fails if a code is not a taxonomy row.
   Harness `GAME_TECHNIQUES=<json>` → `compare_techniques.py`. Cuts matched to StatsBomb's: receiving = every pass aimed at a
   mate; saves = on target only; through ball = into space past their second-last man (else `pass-leading`).
3. **R3 — one rating per technique, played.** `GameServer::techniqueScale` names every kick the brain orders, finds the
   kicker's rating (his own, else the nearest ancestor he is rated on, else ×1) and hands `World::setAction` an error scale:
   rating r → × (1.5 − r/100) on the kick's aim and power error (50 = ×1). Switch `physics.ratings.techniques` (default 0).
   Headers, tackles and saves come next (decided inside World: per-slot arrays at kick-off).
4. **R4 — every player's real rating.** `fit_player_techniques.py`: his success shrunk toward the league by 20 attempts, his
   percentile among players with ≥ 10 attempts. 394 / 397 squad players, 5,083 ratings over 29 techniques. **Limit:**
   success only, not difficulty — a creative passer who tries harder balls rates low (Özil short 41, through 29); an
   expected-v-actual (xPass-style) rating is the refinement.
5. **R5 — build the missing actions**, each arriving with its rating: volley / half-volley, cutback, low driven cross,
   in/out-swing, keeper throw and punch, nutmeg / feints, overhead, diving header, backheel (⛔ on the 🦶 page).

## R3 finding: kick accuracy is not what decides a pass in our engine (11/30)

R3 as first built scales each kick's aim and power error by the kicker's technique rating. A/B (Arsenal v Leicester,
Spurs v West Brom, 8 matches an arm): no measurable per-player effect — rating v change in his engine success r = 0.00 over
125 player × technique cells. The lever test says why: every kick's error ×0.25 / ×1 / ×2 / ×3 → pass completion 75.4 /
75.0 / 75.1 / 73.8 %. Passes are won and lost by pressure, interceptions and the receiver, not the strike. So a technique
rating has to act on what separates real passers: which passes he dares (a high long-pass rating tries more), his release
under pressure, his weight, and the receiver's first touch. R3 stays off live (`physics.ratings.techniques` = 0) until
redesigned that way; the harness knob `physics.kick.err_x` stays for tests.

## R3 redesigned: the rating acts on his choice, within his position (11/30, migs 5175–5176)

**The lever map.** 8 matches an arm (Arsenal v Leicester, Spurs v West Brom, seeds 7100/7300), pass completion (baseline
75.1 %, real 79.1):

| lever (league-wide) | completion | verdict |
|---|---|---|
| every kick's error ×0.25 … ×3 (the first R3) | 75.4 … 73.8 | weak |
| receiver control speed 10 / 24 m/s (16 now) | 72.4 / 75.2 | only hurts — balls rarely arrive past 16 |
| receiver settle 100 / 700 ms (350) | 75.5 / 75.6 | none |
| pass arrival pace ×0.8 / ×1.25 (`physics.pass.arrive_x`) | 74.7 / 75.3 | weak |
| ground-pass risk weight 0.1 / 0.5 (0.25) | 75.3 / 75.3 | flat league-wide (moves WHO completes) |
| **high-ball risk weight 0.5 (1.0)** | **78.9** (aerial duels 57 → 38, real 44) | **the lever** — fewer high balls |
| the read's reach for their men 0.9 / 2.0 m (`physics.pass.read_reach_m`, 1) | 74.9 / 74.4 | none |

**The engine already makes most of the spread.** With no ratings on, outfielders' engine success per technique matches the
real between-player spread from position and situation alone: receiving sd 14.2 v real 15.0 (r 0.90 with his R4 rating),
driven medium r 0.50, short push r 0.53. R4's percentile is mostly position — applying it would count the position twice.
What is left inside a position (StatsBomb PL 2015/16, 30+ attempts, binomial noise removed): short push 3.0 pts, driven
medium 3.8, chip 4.8, long lofted 8.8, switch 9.1, receiving 10.8. So **`role_rating`** (mig 5176) = his success shrunk 20
attempts toward his position group's mean, his percentile in the group (CB · FB · DM/CM · AM · WIDE · ST · GK).

**The mechanism.** `game_technique_effects` (mig 5175: technique → effect, per point off 50, clamp; rows on one effect
multiply) → `GameServer::applyTechniqueEffects` → brain params `tq.slot<s>.risk_ground | risk_high | read_reach` →
`Possession` `[behaviour: poss_pass_risk_rating]`: his rating scales how often he still plays a pass the race read says they
win. Harness sweep: `GAME_PARAMS=tq.pp.<technique>.<effect>=<per_point>`.

**Measuring it.** Per-player change is noise at this sample: two baselines differing only by seed show r up to −0.42 and a
13.6-pt top-v-bottom gap on long balls. The measure is POOLED by role band — every top-third passer's attempts v every
bottom-third's (`band.py`), 16 matches an arm. Target gap = 2.2 × the within-position sd (top-third mean − bottom-third mean
of a normal): driven medium ≈ 8.3 pts.

| driven medium, per point | top-v-bottom gap | long balls tried, top / bottom passers |
|---|---|---|
| 0 | +3.1 | 697 / 806 |
| −0.015 | +5.7 | 514 / 949 |
| −0.03 + risk_high −0.03 | +8.2 | 374 / 1114 — and goals 2.28 → 3.00 |
| **−0.03 alone (fitted, mig 5185)** | **+6.0** | 671 / 842 — completion 75.7 → 75.5 %, goals 2.28 → 2.28 |

Fitted −0.03 (clamp −0.9 … +2: 80+ plays ×0.1 of the forced ground passes, 20 plays ×1.9): two-thirds of the way to 8.3;
stronger only saturates the top end. It goes live with the next fh-game image (`make game-deploy` + restart).

**Long balls are not a choice rating.** Scaling his high-ball risk changes how many he tries, not how many come off (the read
cannot tell which high balls fail — mig 1645's note): the gap only opens when top passers stop trying (−46 %) and poor ones
try 38 % more — nothing says real good long passers try fewer. `risk_high` stays 0.

**Nor a delivery rating (mig 5188).** Lofted kicks' error ×0.25 → long lofted completion 34.4 → 38.5 %, ×3 → 34.2 % (one-sided,
+4 at best v a real within-position gap ≈ 19). As a per-man effect (`loft_err`, −0.015) over 16 matches the band gap moved
−1.5 → +2.0 but on the wrong side (top 36.5 → 36.2, bottom 38.0 → 34.2; ±1.8 per band) — noise. `loft_err` stays 0, plumbed.
Left: **targeting** — the aerial duel is already per man (bodies' aerial share), but the pass read only asks who arrives
first, so no passer aims his drop at his strong header v their weak one. A long-ball rating weighs that matchup. Next.

**…but every man's aerial share was 50** — nothing set a body's `aerial()`, so every duel was a coin flip and there was no
strong header to aim at. Fixed underneath first (migs 5190, 5200): R1 had counted only StatsBomb's 'Aerial Lost' events; the
winner is the next action flagged `aerial_won` — both counted now (44.3 duels a match v the known 44.1, 50.0 % won), each man's
`def-aerial-duel` won % shrunk 20 duels toward 50. `GameServer::applyAerials`: share = 50 + `physics.aerial.share_per_pct` ×
(his won % − 50), clamped 5-95. Fit on the slope of each man's engine win % on his real (16 matches an arm, 40 men 10+ duels):

| share_per_pct | slope | r | real 55 %+ men win | real ≤ 45 % men win | goals a match |
|---|---|---|---|---|---|
| 0 (before) | −0.13 | −0.22 | 49.4 % | 51.9 % | 2.28 |
| 1.1 | 0.77 | 0.72 | 61.1 % | 42.4 % | 2.75 |
| 1.67 | 1.51 | 0.89 | 74.3 % | 34.4 % | 2.56 |

**1.3** (interpolated for slope 1; above 1 because a big centre-back often meets a small forward). The harness logs each duel's
loser (`ActionRecord::beaten`, record only) for the per-man count.

**Targeting tested and dropped (11/30).** With real aerial shares in, weighing each high ball by the duel odds at its drop
(league-wide t = 0 / 1 / 2) gave long lofted completion 35.7 / 35.7 / 32.5 % — removed, no ghost code. Why: only ~25 % of
our midfield high passes have a duel at them; the rest are lost to a man ALONE under it (lone headers 45 a match). Midfield
high passes: completed 50.9 % (real 46.0), lost in the air 32.2 (26.8), on the ground 11.7 (21.5). The pass read
(`Reads::loftSafe`) races to the landing and does not see their man heading it on the way down while ours runs in — so no
passer rating can separate good long passers until the read sees what decides the ball. That is a league-wide engine fix
(the high-ball read), and the long-ball rating waits on it.

**The header read (G5.11's `physics.receive.read_header`, never shipped) is not that fix by itself.** On (8 matches): midfield
high balls lost in the air 32.4 → 23.2 % (real 26.8) but own-third 30.9 → 41.5 (26.5), aerial duels 51 → 61 a match (44.1),
lone headers 47 → 63, long lofted completion 35.7 → 32.5 %, goals 2.81 → 1.81. It makes everybody head more, not the passer
smarter — the wall §8.108 hit with crosses (where the defenders stand when it comes down). Long balls, crosses and headers
are one high-ball realism slice, measured on DFL tracking at the drop; the long-ball rating waits for it.

**Keepers from real records (12/01, mig 5227).** A shot is saved when it comes within the keeper's reach for their shot
(`physics.keeper.shot_reach_m` 0.9 m, fitted league-wide to the real 70.4 %) — the same reach for every keeper.
`GameServer::applySaves`: his own reach = 0.9 m + `physics.keeper.reach_per_pct` cm × (his real save % − 71), his StatsBomb
standing + diving saves pooled (saved / on target faced; league 71.4 % over 3,154 shots), shrunk 40 shots toward 71, clamped
30-200 cm (`PlayerSkill::keeper_shot_reach_cm`, −1 = the league's). Starting keepers run Boruc 62.5 % … Čech 76.9 %. The
harness counts each keeper's shots on target faced / saved (`|gk-save` in GAME_TECHNIQUES players). 32 matches an arm:

| cm per point | league save % | real-good (73.3 %+) v real-poor (≤ 71 %) engine save % | gap (real +9.0) |
|---|---|---|---|
| 0 | 70.3 | 68.8 v 69.1 | −0.4 |
| **1.5 (mig 5227)** | 66.8 | 67.2 v 59.2 | **+8.0** |
| 3 | 71.1 | 71.9 v 68.6 | +3.3 (noise) |
| 5 | 67.5 | 76.7 v 49.3 | +27.4 |

~300 shots on target an arm, so ±4-5 a band; 1.5 reproduces the real gap, 5 is far past it. Caveat: the open data has no
post-shot xG, so a real save % also carries the shots his defence let through.

**"Keepers save about ¼ of the real" was a ruler, not the engine.** StatsBomb's count is every shot on target faced (a goal
= a failure), success = saved; `game_technique_ours` counted only the balls our keeper touched (`Done::KeeperSave`), success
= HELD (42.9 %). On the real cut (the per-keeper counter above) our keepers face ~4.6 on target a team-match and save
66-71 % v the real 71.4.

## Where it stands (12/01)

- **First technique rating that works in the engine:** driven medium pass, within his position (mig 5185) — widens the
  real-style gap between good and poor passers in a position, league totals unchanged. Long balls, receiving and the rest
  are rows at strength 0 or not yet rows; the long ball needs a contest-based effect.
- **Aerial duels per man from real records** (mig 5200): Lovren, Olsson, van Dijk win; the duel is no longer a coin flip.
- **Tackles per man from real records** (mig 5204): a tackle in reach is won at exactly his `tackle_success_pct` — it was 60 for
  everyone; now his real success (shrunk 20 toward 60). Pooled by record over 16 matches: real-good (65 %+) v real-poor (55 %-)
  tacklers' engine gap −4.2 → +3.5 pts (±5; outcomes outside the roll dilute it). Per-man counts are too thin for a slope.

- **Keepers' shot reach per man from real save %** (mig 5227): real-good v real-poor keepers' engine gap −0.4 → +8.0 (real +9).

- Of the 37 attributes only **pace** changes the engine; seven more are plumbed at strength 0 (not fitted to the real
  between-player spread) — the 📊 Ratings tab says so (✅ / 🟡 / ⛔). The harness scratch DB has no `game_rating_effects`.
- Engine v real (48 team-matches, `game_technique_ours`): passes, throw-ins, aerial duels, tackles (62 % won v 60),
  headed clearances, long shots on the real numbers; too many lofted (×1.9), chips (×3), balls in behind (×4); too few
  switches, foot clearances, corners, far-post crosses (×0.12). (Keepers' "¼ of the real" was the ruler's cut — on StatsBomb's, 66-71 % v 71.4.)

## Sources

StatsBomb Open Data, Premier League 2015/16 (events). Technique tree: the club's coaching-book library (game_technique_sources).
