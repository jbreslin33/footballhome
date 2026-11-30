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

## Where it stands (11/30)

- Of the 37 attributes only **pace** changes the engine; seven more are plumbed at strength 0 (not fitted to the real
  between-player spread) — the 📊 Ratings tab says so (✅ / 🟡 / ⛔). The harness scratch DB has no `game_rating_effects`.
- Engine v real (48 team-matches, `game_technique_ours`): passes, throw-ins, aerial duels, tackles (62 % won v 60),
  headed clearances, long shots on the real numbers; too many lofted (×1.9), chips (×3), balls in behind (×4); too few
  switches, foot clearances, corners, far-post crosses (×0.12); keepers save about ¼ of the real.

## Sources

StatsBomb Open Data, Premier League 2015/16 (events). Technique tree: the club's coaching-book library (game_technique_sources).
