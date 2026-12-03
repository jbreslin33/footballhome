# Goals conceded vs our out-of-possession principles (PL 2015/16)

**Question.** Is our list of defending principles of play (`game_play_principles`, side `defend`/`both`) complete?
**Test.** Tag every Premier League 2015/16 goal with the defending principle that broke. If a real share of
open-play goals breaks none of our cards, a principle is missing.

> **Update 12/01 (owner: "don't count throw ins unless it goes right into box after" · "or maybe reduce count to 5
> seconds?").** A throw-in is now a set piece only when the throw, or the very next pass, lands in the box (62 → 12
> goals at 15 s). The set-piece window is a knob, `GOALS_N_SET` (default 15 s). The tables below were made before
> this change. New figures:
>
> | | 15 s window | 5 s window |
> |---|---:|---:|
> | corners / indirect FK / direct FK / throw-in into the box | 129 / 69 / 25 / 12 | 87 / 44 / 25 / 5 |
> | **set pieces, no penalties** | **235 (22.9 %)** | **161 (15.7 %)** |
> | penalties (counted on their own) | 74 (7.2 %) | 74 (7.2 %) |
> | open play + counter goals | 679 | 753 |
> | open play: ≥ 1 current card / only a candidate / no card | 62.4 / 19.3 / 8.7 % | 60.2 / 22.3 / 8.2 % |
> | open play: rebound / second ball in the box | 97 | 115 |
>
> 5 s = the first phase (delivery + first contact); 5–15 s = the second phase, mostly half-clearances that come back
> into the box as rebounds — the same gap as the one in the conclusion.
>
> **Penalties traced to the move that won them (12/01, owner "yes").** The kick is only how the goal is scored; the
> principle broke on the move before (`trace_penalty`: the last penalty foul / handball before the kick, then what the
> fouled side did just before it). n = 74:
>
> | move that won it | penalties | card that broke |
> |---|---:|---|
> | duel or receiving in the box, nothing before it | 29 (39 %) | — (ambiguous: a mistimed tackle, a pull) |
> | at a corner / free kick / throw-in | 17 (23 %) | — (set-piece defending) |
> | the fouled man had just beaten a defender | 11 (15 %) | Pressure, Cover |
> | cross (foul or handball on it) | 10 (14 %) | Mark |
> | through ball / pass behind the line | 7 (9 %) | Cover, Balance |
>
> 28 of 74 land on a current card; open play + counter + open-play penalties together: 61 % on a current card
> (62 % without them) — penalties don't change the picture. The big "duel in the box" group reads most like
> *going to ground in the box* — a Delay idea ("stay on your feet") — but events can't show it, so it stays ambiguous.
>
> **Close the passing lanes (12/01, owner "yes"):** filed as a way to do Compactness (mig 5213), not a card —
> Denmark, Wales, Bielsa ×2 link to Compactness as part of it; Compactness 22 → 24 sources.
>
> **What it means for game models (12/01):** of the 64 game models mapped to principle cards, none names all 14
> fundamental principles (best: 3 attacking + 4 defending); Balance and Cover almost never appear. Models take the
> universal principles for granted and write down only their choices. The 🗺 Game models tab now shows every model
> inheriting all of them, plus what it puts first and what it gives up on purpose (mig 5212).

Script: `game/scripts/benchmarks_goals_conceded_principles.py` (Python stdlib, same loading style as the
`benchmarks_statsbomb_*` scripts).

```
nice -n 10 python3 -I game/scripts/benchmarks_goals_conceded_principles.py ~/football-data/statsbomb/pl1516
```

Data: StatsBomb Open Data, PL 2015/16 events, all 380 matches. Free with attribution to StatsBomb. 1,026 goals
(the real season total), including 38 own goals. Every shot that scored has a `shot.freeze_frame`, which gives
defender positions at the moment of the shot. There is no 360 data, so we can't see positions at the moment of
the pass.

Cards tested: Pressure, Cover, Balance, Compactness, Delay, Immediate regain, Deny the shot, Stop their
progress, Mark, Defensive unity, Keep our organisation, Interception and anticipation, Rest defence.
Candidates (not yet cards): **Close the passing lanes / deny the key pass** and **Protect the centre and the box**.

## Method

1. **Origin.** Set pieces are tagged first:
   - penalty (`shot.type`)
   - direct free kick (`shot.type`)
   - corner, indirect free kick or throw-in, when the restart pass came from the scoring team in the same
     possession and the shot followed within 15 s

   Otherwise:
   - **Counter**: an open-play regain in the scorer's own half (x < 60), with the shot within 15 s and at most
     5 passes. StatsBomb's own `From Counter` label with the shot within 20 s also counts.
   - **Build-up**: everything else.
   - **Own goal**: a bucket of its own (`Own Goal Against`), not tagged further.
2. **Mechanism** (open play and counters only). The first rule that matches wins:
   1. error / loss in own third
   2. rebound
   3. key-pass type: cut-back, then cross, then through ball, then over the top
   4. shooter's dribble
   5. pass between the lines
   6. long shot
   7. other key pass into the box
   8. other
3. **Principles.** Each mechanism maps to cards by the rules table below. Some rules are conditional, using:
   - `under_pressure` on the shot and on the key pass
   - from the freeze frame: the distance to the nearest outfield defender, and how many outfield defenders
     stand in the triangle from the shooter to the two posts
   - whether the shot came from the central corridor of the box (y 30–50, the goal-area width)
4. **Deny the shot** is judged separately on every open-play goal, as a "last line" flag. It counts as broken
   when the shooter was free (no `under_pressure` and no outfield defender within 2 m) or when no outfield
   defender stood in the shooting lane. It is kept out of the coverage figures because it breaks on nearly
   every goal by definition: a goal means the shot wasn't denied.

## Rules table

| mechanism | detected as | current cards | candidate | condition |
|---|---|---|---|---|
| counter (added to the mechanism) | origin = counter | Immediate regain, Rest defence, Delay | – | always |
| through_ball | key pass `technique = Through Ball` | Cover, Balance | Close the passing lanes | always |
| over_the_top | key pass High, at least 25 m, ends in the box, not a cross | Cover, Balance | – | always |
| cross | `pass.cross`, or from the wide channel (y < 18 or y > 62, x ≥ 80) into the box | Mark / Pressure / Balance | Protect the centre and the box | Mark if the scorer was free; Pressure if the crosser was not under pressure; Balance if the shot was on the far side of the goal from the cross; candidate if the shooter was central; none of these → ambiguous |
| cut_back | `pass.cut_back` | Mark | Protect the centre and the box | candidate if the shooter was central |
| between_lines | forward ground pass (at least 10 m) in the last 10 s, received in the hole (x 80–102, y 18–62) | Compactness | Close the passing lanes | always; the two can't be told apart |
| dribble | shooter completed a Dribble in the last 10 s | Pressure, Cover | – | always |
| long_shot_free | shot from more than 20 m, not under pressure | Pressure, Deny the shot | – | always |
| long_shot_pressed | shot from more than 20 m, under pressure | – | – | ambiguous (the finish or the keeper) |
| box_pass | any other key pass that ends in the box | Mark | Protect the centre and the box | Mark if the scorer was free, else ambiguous; candidate if the shooter was central |
| rebound | the scoring team shot in the previous 6 s, or a defender's clearance, block or keeper touch in our box in the previous 5 s, then a shot from the box | – | Protect the centre and the box | no current card covers second balls in the box |
| error_own_third | a defending-team `Error` event, or the defenders lost the ball in their own third (incomplete pass, miscontrol, dispossessed, failed dribble, tackled on a carry) and the shot came within 15 s | – | – | an in-possession error, which no out-of-possession card covers |
| other | none of the above (mostly carry-and-shoot and scrambles) | – | – | ambiguous |
| set_piece | penalty, direct FK, corner, indirect FK, throw-in within 15 s | – | – | set-piece defending isn't an open-play principle |

## Results

### Origin (all 1,026 goals)

| origin | goals | % |
|---|---:|---:|
| build-up | 508 | 49.5% |
| corner | 129 | 12.6% |
| counter | 121 | 11.8% |
| penalty | 74 | 7.2% |
| indirect FK | 69 | 6.7% |
| throw-in | 62 | 6.0% |
| own goal | 38 | 3.7% |
| direct FK | 25 | 2.4% |

Set pieces: 359 goals (35%). Open play and counters: 629 goals (61%).

### Mechanism (open play and counters, n = 629)

| mechanism | goals | % | of which counters |
|---|---:|---:|---:|
| cross | 128 | 20.3% | 16 |
| rebound / second ball | 92 | 14.6% | 8 |
| other pass into the box | 91 | 14.5% | 17 |
| through ball | 81 | 12.9% | 32 |
| error / loss in own third | 63 | 10.0% | 6 |
| other (ambiguous) | 58 | 9.2% | 11 |
| long shot, unpressured | 35 | 5.6% | 4 |
| pass between the lines | 34 | 5.4% | 15 |
| dribble past a man | 30 | 4.8% | 10 |
| cut-back | 14 | 2.2% | 2 |
| long shot, pressured | 3 | 0.5% | 0 |

### Principles that broke (open play and counters, n = 629; one goal can break several)

| principle | goals | % |
|---|---:|---:|
| Pressure | 178 | 28.3% |
| Delay | 121 | 19.2% |
| Immediate regain | 121 | 19.2% |
| Rest defence | 121 | 19.2% |
| Cover | 111 | 17.6% |
| Balance | 109 | 17.3% |
| Mark | 97 | 15.4% |
| Deny the shot (as a mechanism: unpressured long shot) | 35 | 5.6% |
| Compactness | 34 | 5.4% |
| Stop their progress | 0 | 0% |
| Defensive unity | 0 | 0% |
| Keep our organisation | 0 | 0% |
| Interception and anticipation | 0 | 0% |
| *Protect the centre and the box (candidate)* | 297 | 47.2% |
| *Close the passing lanes (candidate)* | 115 | 18.3% |
| ambiguous | 115 | 18.3% |

Last-line facts from the freeze frames (open play, n = 629, every goal has a frame):

- **Deny the shot broke on 554 goals (88%).** On 302 (48%) the shooter was free (no defender within 2 m and not
  under pressure). On 457 (73%) no outfield defender stood in the shooter-to-posts lane.
- On 442 goals (70%) the shooter was in the central corridor of the box.
- The key passer was under pressure on only 77 of 445 goals that had a key pass (17%).
- Crosses (n = 128): 50 headers; the scorer was free on 38; the crosser was unpressured on 113; the shooter was
  central on 117.
- Set pieces from corners, indirect FKs and throw-ins (n = 260): 100 headers. The scorer had no defender within
  2 m on 85 of them (Mark would apply if set-piece defending were in scope).

### Coverage (mechanism rules only; the Deny-the-shot last-line flag is not counted)

| set | goals | ≥ 1 current card | ONLY candidates | ambiguous only | no card, no candidate |
|---|---:|---:|---:|---:|---:|
| all goals (incl. set pieces and own goals) | 1026 | 393 (38.3%) | 124 (12.1%) | 55 (5.4%) | 454 (44.2%) |
| excl. own goals | 988 | 393 (39.8%) | 124 (12.6%) | 55 (5.6%) | 416 (42.1%) |
| **open play + counter** | **629** | **393 (62.5%)** | **124 (19.7%)** | **55 (8.7%)** | **57 (9.1%)** |
| build-up only | 508 | 272 (53.5%) | 124 (24.4%) | 55 (10.8%) | 57 (11.2%) |
| counter only | 121 | 121 (100%) | 0 | 0 | 0 |

How the open-play goals outside the "current card" column break down:

- **No card, no candidate (57).** All of them are error / loss in own third: in-possession mistakes, which are
  outside the out-of-possession list by design.
- **Only candidates (124).** 84 rebounds or second balls in the box, 33 passes into the box where the scorer
  *was* marked (within 2 m) and still scored, and 7 crosses with a pressured crosser and a marked scorer on the
  near side. Every one of them maps to *Protect the centre and the box*. *Close the passing lanes* is never the
  only tag, because by rule it always comes paired with Compactness or with Cover/Balance.
- **Ambiguous only (55).** 47 "other" (carry-and-shoot, scrambles), 5 passes into the box with the scorer
  marked, and 3 pressured long shots. On 42 of these the last-line flag still says Deny the shot broke.

Counters are 100% covered by construction: the rule always adds Immediate regain, Rest defence and Delay.

### Examples to check on video (match id, minute, scorer v conceding team)

- **Counter (121):** 3753972 9' Bournemouth v Swansea · 3754056 70' Everton v Stoke · 3754114 65' Chelsea v Crystal Palace · 3754197 24' Man City v Tottenham · 3754287 64' Chelsea v Watford
- **Build-up (508):** 3753972 25' Bournemouth v Swansea · 3754043 51' Tottenham v Bournemouth · 3754116 24' Swansea v Chelsea · 3754193 21' Bournemouth v Man City · 3754270 46' Tottenham v Stoke
- **Corner (129):** 3753974 92' Everton v Newcastle · 3754054 58' Sunderland v Man City · 3754128 71' Aston Villa v Bournemouth · 3754219 78' West Brom v Bournemouth · 3754305 24' Arsenal v Liverpool
- **Throw-in (62):** 3753975 45' Sunderland v Bournemouth · 3754034 83' Everton v Southampton · 3754102 25' Newcastle v Norwich · 3754171 19' Arsenal v Man United · 3754273 47' Watford v West Ham
- **Indirect FK (69):** 3753976 73' Swansea v Arsenal · 3754055 91' Liverpool v Chelsea · 3754154 1' Liverpool v Newcastle · 3754217 52' Chelsea v Arsenal · 3754273 38' Watford v West Ham
- **Penalty (74):** 3753972 38' Swansea v Bournemouth · 3754047 61' Liverpool v Swansea · 3754119 47' Sunderland v Newcastle · 3754166 64' Leicester v Everton · 3754252 87' Everton v Newcastle
- **Own goal (38):** 3753978 53' (Swansea OG, Southampton credited) · 3754041 91' · 3754115 53' · 3754177 27' · 3754208 6'
- **Cross (128):** 3753972 9' Bournemouth v Swansea · 3754046 80' Everton v Crystal Palace · 3754112 78' Southampton v Newcastle · 3754192 46' West Ham v West Brom · 3754256 21' Man United v Everton
- **Rebound (92):** 3753972 27' Swansea v Bournemouth · 3754043 51' Tottenham v Bournemouth · 3754110 0' West Ham v Man City · 3754178 84' Watford v Aston Villa · 3754250 27' Leicester v Aston Villa
- **Pass into the box (91):** 3753972 25' Bournemouth v Swansea · 3754057 41' Tottenham v Norwich · 3754125 65' Chelsea v Everton · 3754210 71' Man United v Norwich · 3754277 89' West Ham v Everton
- **Through ball (81):** 3753973 60' West Ham v Chelsea · 3754071 60' Sunderland v Swansea · 3754147 82' Tottenham v Man City · 3754214 62' Liverpool v Aston Villa · 3754264 58' Chelsea v Newcastle
- **Error in own third (63):** 3753973 16' West Ham v Chelsea · 3754042 12' West Brom v Liverpool · 3754131 27' Bournemouth v West Ham · 3754197 60' Tottenham v Man City · 3754246 55' Man City v Watford
- **Between the lines (34):** 3753995 71' Southampton v Chelsea · 3754051 84' Watford v Liverpool · 3754088 37' Man United v Newcastle · 3754151 60' Swansea v Norwich · 3754249 49' Man City v Aston Villa
- **Long shot, unpressured (35):** 3753986 64' Liverpool v Stoke · 3754027 66' Tottenham v Sunderland · 3754064 16' Liverpool v Southampton · 3754162 1' Bournemouth v Man United · 3754260 40' Man City v Crystal Palace
- **Dribble (30):** 3753985 85' Liverpool v Stoke · 3754042 22' Liverpool v West Brom · 3754082 48' Sunderland v Everton · 3754179 83' Tottenham v Crystal Palace · 3754264 8' Chelsea v Newcastle
- **Other / ambiguous (58):** 3753980 41' Arsenal v Everton · 3754029 2' Tottenham v Aston Villa · 3754088 89' Newcastle v Man United · 3754174 12' Leicester v Arsenal · 3754277 12' Everton v West Ham
- **Only-candidate (124):** 3753972 27' Swansea v Bournemouth · 3754056 21' Everton v Stoke · 3754120 8' Southampton v West Ham · 3754203 54' West Ham v Leicester · 3754275 70' Leicester v Liverpool

## Limits

- **No positions before the pass.** The freeze frame is taken at the shot. Without 360 data we can't see where the
  back line, the cover man or the far-side defender stood when the through ball or cross was played. Cover and
  Balance for through balls are therefore *assumed* by rule, not measured.
- **Compactness vs Close the passing lanes can't be separated.** A pass into the hole is consistent both with
  too much space between the lines and with an open lane through a compact block. Event data has only the ball
  and the actors, so the script tags both. That is why the passing-lanes candidate is never the only tag.
- **Pressure on the passer** comes only from StatsBomb's `under_pressure` flag (a pressure event nearby). It
  can't say whether a man *should* have pressed or was rightly holding a lane.
- **Umbrella cards are untestable here.** Stop their progress, Defensive unity, Keep our organisation and
  Interception describe the whole team or a moment we can't see. Event data scores 0 for them, which means
  "not measurable", not "never broke".
- **Centrality isn't evidence of a failure.** About 70% of open-play goals come from the central corridor of the
  box, because that is where goals come from. The "Protect the centre" tag on crosses and box passes describes
  the shot, not a proven defensive mistake.
- **Coverage depends on the rules.** Counters are covered 100% by construction, and the cross rule adds Pressure
  whenever the crosser was unpressured (113 of 128). Different rules would give different shares. Thresholds
  are documented at the top of the script and can be changed there.
- **"Free" means no defender within 2 m.** A marker 1.5 m away who lost the header counts as "marked".

## Conclusion

- **The out-of-possession list is nearly complete for how open-play goals are created.** 62% of open-play goals
  map to at least one current card. Another 9% are ambiguous (mostly carry-and-shoot and scrambles, where Deny
  the shot usually broke as well). The 9% that map to nothing are all in-possession errors in our own third,
  which no out-of-possession card should cover. They belong to in-possession principles (safe circulation at
  the back), plus Immediate regain once the ball is lost.
- **One real gap: the second ball in our box.** 92 open-play goals (15%) are rebounds and second balls: a shot
  saved or blocked, or a clearance, then the follow-up goes in. 84 of them map to no current card. Mark (track the
  follow-up runner) and Deny the shot touch them only loosely. That is a real share, and it is the strongest
  case for **Protect the centre and the box**, provided the card's definition explicitly includes "first to the
  second ball, clear the danger, track the follow-up runner". As a bare "stay central" card it would add little:
  centrality describes almost every goal and isn't a failure in itself.
- **Close the passing lanes / deny the key pass doesn't earn a card on this evidence.** It never appears
  alone. Every goal it fits is also explained by Compactness (between the lines) or by Cover/Balance and
  Pressure (through balls). Event data can't separate it from those cards. Key passers were unpressured 83% of
  the time, which fits both "nobody pressed" and "the lane was open". Testing it properly needs 360 or
  tracking data at the moment of the pass.
- **Set pieces (35% of all goals) are outside every card.** That is expected. The data suggests set-piece
  defending (scorer unmarked on about a third of corner, FK and throw-in goals) belongs to a separate
  set-piece set, not to the open-play principles.

## Sim vs real (engine 54f903d6)

**Question.** Do our sim's goals come about the way real goals do? For each mechanism, compare its share of sim goals
with its share of the 1,026 PL 2015/16 goals. Where the shares differ, the mechanism points to the modelling layer to
fix: a defending principle not held, a player read missing, or a technique or rating that is off.

### Method

- **Trace.** `fh-game-match` has a new env switch, `GAME_GOAL_TRACE=<path>`. It is record only: one line per executed
  action (`World::actionLog`), per change of the side on the ball, per take-on completed (the harness's own cut), and
  per restart or goal. Each action line carries the nearest outfield opponent, a pressure flag, and the number of
  outfield opponents in the triangle from the actor to the posts. A 15-minute match gave byte-identical stdout with and
  without the switch.
- **Script.** `game/scripts/benchmarks_sim_goals_vs_real.py` imports the real script. It turns every sim position into
  StatsBomb's frame and walks each sim goal back through the scoring possession, using the same rule order and the same
  thresholds (`N_SET` 15 s, counter 15 s / 5 passes, 20 m long shot, 2 m "free", box, corridor and wide channel).
- **What the sim can't give exactly:**
  - StatsBomb's `under_pressure`. Here it means an outfield opponent within 2 m, or within 4.5 m and closing at
    1 m/s or more. That is looser than the analysts' flag, so the free and pressed splits aren't comparable.
  - `pass.cross`. Here: `Why::Cross`, or the wide-channel rule.
  - Through ball. Here: `Why::InBehind` (the harness's §8.265 key-pass cut) or TechniqueOf's pass-through.
  - `cut_back`. Here: a ground pass from x ≥ 108, outside the goal-area width, played back into the box.
  - No `Error` events and no `From Counter` pattern. Only the regain rules apply.
  - Free kicks, kick-offs and drop balls are taken as a live ball in the World. The restart is the next touch by the
    side awarded it.
- **Run.** 40 matches × 90 min, seeds 7100–7499, 8 PL pairings × 5 (Leicester–Arsenal, Man City–Spurs,
  Chelsea–Liverpool, Stoke–West Ham, Spurs–Southampton, Everton–Watford, Man Utd–Palace, Sunderland–Norwich).
  Built from HEAD plus the trace; physics from `fh_game_scratch`, plans from `footballhome`. The box was shared with
  four other harness runs.

```
GAME_GOAL_TRACE=gt.txt POSTGRES_DB=fh_game_scratch GAME_PLAN_DB=footballhome GAME_MATCH_SEED=7100 \
  GAME_TEAM_HOME="Leicester City" GAME_TEAM_AWAY=Arsenal fh-game-match 5 90
python3 -I game/scripts/benchmarks_sim_goals_vs_real.py gt*.txt --real-cache real.json
```

**The sim scored 212 goals in 40 matches (5.30 a match; real 2.70).** So every "a match" ratio below starts from
about 2×. The share column is the one to read for how goals are made. `**` marks a share ratio below 0.67 or above 1.5.

### Origin (all goals)

| origin | real n | real % | sim n | sim % | sim/real share | sim/real a match |
|---|---:|---:|---:|---:|---:|---:|
| build-up | 558 | 54.4 | 154 | 72.6 | 1.34 | 2.62 |
| counter | 121 | 11.8 | 20 | 9.4 | 0.80 | 1.57 |
| **corner** | 129 | 12.6 | 6 | 2.8 | **0.23** | 0.44 |
| indirect FK | 69 | 6.7 | 14 | 6.6 | 0.98 | 1.93 |
| throw-in into the box | 12 | 1.2 | 3 | 1.4 | 1.21 | 2.38 |
| direct FK | 25 | 2.4 | 4 | 1.9 | 0.77 | 1.52 |
| **penalty** | 74 | 7.2 | 4 | 1.9 | **0.26** | 0.51 |
| own goal | 38 | 3.7 | 7 | 3.3 | 0.89 | 1.75 |

### Mechanism (open play and counters: real 679, sim 174)

| mechanism | real n | real % | sim n | sim % | sim/real share | sim/real a match |
|---|---:|---:|---:|---:|---:|---:|
| cross | 142 | 20.9 | 41 | 23.6 | 1.13 | 2.74 |
| **pass into the box** | 98 | 14.4 | 15 | 8.6 | **0.60** | 1.45 |
| **rebound / second ball** | 97 | 14.3 | 11 | 6.3 | **0.44** | 1.08 |
| through ball | 83 | 12.2 | 20 | 11.5 | 0.94 | 2.29 |
| error / loss in own third | 65 | 9.6 | 24 | 13.8 | 1.44 | 3.51 |
| other | 65 | 9.6 | 13 | 7.5 | 0.78 | 1.90 |
| between the lines | 36 | 5.3 | 12 | 6.9 | 1.30 | 3.17 |
| **dribble** | 34 | 5.0 | 2 | 1.1 | **0.23** | 0.56 |
| cut-back | 16 | 2.4 | 4 | 2.3 | 0.98 | 2.38 |
| over the top (lofted, 25 m+, into the box) | 0 | 0 | 8 | 4.6 | – | – |
| **long shot (free + pressed)** | 43 | 6.3 | 24 | 13.8 | **2.18** | 5.30 |
| (ball in behind: through + over the top) | 83 | 12.2 | 28 | 16.1 | 1.32 | 3.20 |

Shot facts (open play, real / sim):

- shooter's nearest outfield defender more than 2 m away: 49 / 56 %
- no outfield defender in the shooter-to-posts lane: 71 / **86 %**
- shot from the central corridor of the box: 70 / 67 %
- headed: 13 / 9 %
- crosses that were headed: **41 / 24 %**
- shot from more than 20 m: **9 / 21 %**

Set pieces (corner, indirect FK, throw-in): headed 92 of 210 real (44 %), **5 of 23 sim (22 %)**.

**175 sim goals were real shots. 20 went in off a pass or cross with no shot at all, and 10 went in off a man's control
touch.**

### The mismatches and the likely layer

1. **Long shots 2.18× — mostly not shots.** 16 of the 24 "long shot" goals are a lofted pass (usually
   `Why::IntoSpace` or `InBehind`, 22 m/s, aimed to drop about 7 m out) struck from 43–57 m. The ball then went into
   the net with no touch from anyone, not even the keeper. Real shots from more than 20 m: 8 of 174 = 4.6 % (real 6.3 %).
   That is about right. *Layer: the keeper and the World, not the shooter.* *Guess:* the keeper's shot reach and dive
   only fire for `their_shot` (World.cpp, a fast kick by the other side). Nobody reads a dropping pass whose bounce
   carries into the goal, the same blind spot as the high-ball read in `Reads::loftSafe`
   (docs/ratings-every-action.md: it does not see the ball on the way down). The 10 goals off a control touch are the
   same family: the ball goes in off a body, not a strike. Next check: trace the keeper's position and order on those
   20 kicks.
2. **Corners 0.23× share (0.44× a match).**
   - Volume: the harness counts about 2.2 corners a team-match, against 5.4 in StatsBomb (3.2 by the DFL dead-ball cut).
   - Conversion: set-piece goals are headed half as often as real (22 v 44 %), and crosses only 24 v 41 %. Box headers
     from corners run 1.7 against 2.0 a team-match.
   - *Layers:* the corner count is defending and clearance behaviour (fewer blocks and clearances sent out; the
     "corners by what put it out" line, §8.349). Conversion is the header read and the attackers' movement at the drop
     (§8.108 wall; concept 146 corner movement still open, §8.369).
   - The open-play cross share is fine (1.13). What's missing is the header on it.
3. **Rebounds 0.44×.** The sim *takes* more rebound shots than real (§8.312: 0.30 v 0.136 a team-match) but scores
   fewer of them as a share. *Guess:* a rebound needs a real save or block in the box first, and our goals are
   dominated by shots with nobody in the lane (86 v 71 %; §8.370: 0-1 goal-side shots 38.6 v 13.9 %). The first shot
   goes in, so the second ball rarely matters. *Layer: defending (Deny the shot / goal-side recovery, §8.370), not the
   follow-up.* The same reason likely explains **pass into the box 0.60×**: the "Mark if the scorer was free"
   situations are crowded out by in-behind and loss goals.
4. **Dribble 0.23× (2 v about 9 expected).** Completed take-ons are near real (16.8 tried / 8.8 done v 18.05 / 10.59
   a team-match), but they almost never come within 10 s before the same man shoots. *Layer: the player's read after
   beating a man* (shoot or carry on into the box). *Guess:* take-ons happen far from goal. Check with the take-on
   spot in the trace.
5. **Penalties 0.26× share** are mostly dilution and small n (4 goals). The harness has 0.10 taken a team-match
   against 0.12 real, so volume is close.

Also near the line: error / loss in own third 1.44×, in line with §8.312 (regains shot at once with the defence gone).
Counters 0.80×. Over the top has no real counterpart, because StatsBomb flags those balls as crosses or through balls.
Read it together with through ball (merged 1.32×).

### Limits

- 40 matches, 174 open-play goals. A bucket of 2–15 goals moves by ±50 % between runs. Treat the ratios as direction,
  not size.
- The sim scores twice the real goals, so share ratios hide absolute excess. Nearly every bucket is over real *per match*.
- The pressure flag isn't StatsBomb's, so the free and pressed long-shot split isn't comparable. Use the merged row.

### Fix 1: only a strike at goal is a shot for the keeper (12/01, mig 5219, `physics.keeper.shots_only`)

Traced (seed 7100 and 7253, `GAME_GK_DIAG` scratch trace): the "long shots" that went in untouched are lofted passes from
50–60 m. Two engine rules treated **any fast ball of theirs** (12 m/s+) as a shot: World's touch shrank the keeper's reach to
the shot reach (0.9 m against his 1.2), and his brain braced for a strike (reaction hold, then a dive line). His own read used
the full reach, so he arrived where he expected to catch it and missed by centimetres.

Now `World::strike_at_goal_` marks a strike: a shot (penalties and free kicks too — the old per-kicker `kick_kind_` skipped
restarts) or a header at goal; any other kick or header clears it. A first try keyed on `kick_kind_` gave keepers their full reach
against headers and penalties, and looked better than it was (goals 5.30 → 4.40); with the strike flag, 40 matches an arm:

| | before | after |
|---|---:|---:|
| goals a match | 5.30 | 5.17 |
| goals off a pass / cross with no shot | 20 | 16 |
| goals off a control touch | 10 | 10 |

**What is left** (one remaining case, tick by tick): the lofted pass passes 0.5 m from him at **2.6–2.9 m** — above his catch
height (`kKeeperReachZ` 2.2 m, a chest height; a keeper's jumping hands reach about 3 m) — and his brain leaves the chase for
"set position" **0.2 s before** the ball arrives, so it drops 3 m behind him and rolls in. Next: a keeper's catch height from
real data, and the chase held to the drop.

### Fix 2, built and left off: the keeper comes for it (12/01; `physics.keeper.claim`, `claim_set`, `catch_z_m`)

**What was built** (engine switches, all off by default; the defaults play byte-identical, 31/31 engine tests):

- `physics.keeper.claim` — their ball (not a strike) that he can take inside his box no later than their first man
  (+ `claim_margin_ticks`, 3): he chases it, whatever the block's "their pass, their man first: nobody chases" says.
- `physics.keeper.claim_set` — chasing a ball still in the air (> 1 m), he eases off over his own stopping run
  (speed × brake τ) and sets under the read's point. `GAME_KEEPER_TRACE` (new, record only) showed why: with `claim` alone
  he ran to the point at 5 m/s, went 1.4–1.5 m past it, was under the ball while it was still 2.7–3.4 m up, and it
  dropped in behind him (seeds 7103, 7253).
- `physics.keeper.catch_z_m` — the height he takes the ball with his hands (default `kKeeperReachZ` 2.2 m). Tried at
  2.8 m: an outfielder's header already reaches 2.3–2.9 m (mig 929, by jumping rating, [FH]), and a keeper's hands at
  full stretch are above his head. Not sourced from data.

**Goals, 40 matches an arm** (same seeds and pairings as above; engine b7321977 + the switches):

| arm | goals a match | pass / cross in, no shot | off a control touch | long shot share | cross share | corner share |
|---|---:|---:|---:|---:|---:|---:|
| off | 5.10 | 19 | 16 | 2.68× | 1.07× | 0.23× |
| claim | 4.47 | 19 | 4 | 3.05× | 0.82× | 0.22× |
| claim + 2.8 m | 3.98 | 19 | 3 | 2.24× | 0.88× | 0.15× |
| claim + set | 3.67 | 7 | 0 | 1.77× | 0.38× | 0.27× |
| claim + set + 2.8 m | **2.92** | 6 | 1 | 0.50× | 0.41× | 0.07× |

**Why it stays off — the keeper-claims ruler** (`game/scripts/benchmarks_keeper_claims.py`): of their high balls into the
box, who touches it first. Real = StatsBomb PL 2015/16 (High Pass ending in the box; out of play not counted).

| | keeper first: corners | crosses | other high balls | outfield first: crosses |
|---|---:|---:|---:|---:|
| **real** | **12.6%** (n 3,092) | **11.0%** (n 5,631) | **5.0%** (n 6,776) | **60.3%** |
| off | 0.0% | 42.6% | 23.3% | 27.7% |
| claim + set | 7.2% | 62.8% | 42.6% | 18.9% |
| claim + set + 2.8 m | 28.6% | 68.8% | 45.1% | 17.1% |

The full set brings goals to the real 2.70 by having the keeper take **six times** the real share of crosses — cross goals
fall to 0.41× their real share and corner goals nearly vanish. That is the right total for the wrong reason. And the
engine was already 4× over on keeper claims before the switches. Two upstream numbers explain it:

1. **Defenders don't attack the ball.** A defending outfielder is first to 17–28% of crosses against 60% real — the
   block's "their pass, their man first: nobody chases" leaves the cross to the keeper or their man.
2. **Crosses land in one band.** 75–81% of sim crosses are aimed 6–9 m off the goal line; real crosses end 3–6 / 6–9 /
   9–12 / 12–15 m at 17 / 30 / 27 / 15%. A ball into the keeper's zone every time is his.

**Next:** defenders attack the cross (outfield first toward 60%), then the crosser's target spread, then re-measure
`claim` + `claim_set` against the 11 / 12.6 / 5% ruler before any of the three goes on.

### Fix 3, measured and left off: defenders to the cross, where crosses land, the keeper's call and his claim zone (12/01–12/02)

Four engine switches, all default off (the defaults play byte-identical; `scripts/check_behaviours.sh` OK, taxonomy rows mig 5256):

- `physics.cross.land_<d>_<s>` (permille, 18 cells) — a cross into space comes down where real ones end: a cell drawn from
  StatsBomb PL 15/16 open-play high crosses into the box, depth 0-3 … 15-18 yd × near / between the posts / far, a spot drawn
  inside it. Only a real cross (from wide, inside 35 m of their line). Before, every one was aimed 7.5 m out between the posts.
- `physics.receive.read_header` (existing, G5.11) — the race reads the head-height point of a dropping ball, so a defender
  can be first to a cross in the air.
- `physics.keeper.call_lead_ticks` — a ball in the air is the keeper's only when he is first by this many ticks over our best
  outfielder; else that outfielder goes. At 0 it can never fire (he is only "first" when nobody beats him).
- `physics.keeper.air_claim_m` (12/02) — a ball in the air is the keeper's only where he would take it within this of his own
  line; else our first outfielder goes. Why: real keepers made 5.5 % of their cross claims 9 yd+ out (34 of 618); ours made
  40–54 % that far out, meeting the ball high on its way down after 5–8 m runs to the penalty spot (`GAME_KEEPER_TRACE`).

**40 matches an arm** (same seeds and pairings as above; the keeper-claims ruler now also prints the keeper's share of each
landing band):

| arm | goals a match | keeper first: crosses | outfield first: crosses | corner goals |
|---|---:|---:|---:|---:|
| **real** | **2.70** | **11.0 %** | **60.3 %** | 12.6 % of goals |
| off | 5.10 | 42.6 % | 27.7 % | 6 |
| read_header + land (35 matches) | 4.09 | 34.2 % | 36.6 % | – |
| + call_lead 9 | 3.73 | 32.6 % | 37.1 % | 0 |
| + call_lead 20 | 3.95 | 27.0 % | 39.7 % | 0 |
| land + call_lead 20 (no read_header) | 3.95 | 30.4 % | 42.5 % | 5 |
| read_header + land + air_claim 8.2 m | 3.60 | 30.4 % | 44.0 % | 1 |

Keeper's share by where the cross lands (0-3 / 3-6 / 6-9 / 9-12 / 12-15 m; real in yards):

| | 0-3 | 3-6 | 6-9 | 9-12 | 12-15 |
|---|---:|---:|---:|---:|---:|
| **real** | **42 %** | **29 %** | **9 %** | **2 %** | **0 %** |
| read_header + land + call_lead 20 | 55 % | 27 % | 34 % | 15 % | 10 % |
| read_header + land + air_claim 8.2 m | 60 % | 42 % | 39 % | 11 % | 4 % |

**What it says:**

- The landing spread puts sim crosses on the real depth spread (11/15/38/21/13 % v 6/17/30/27/15 %) but by itself does not
  change who wins them.
- The header read is what gets defenders to the ball (28 → 37–44 %), but in every arm with it corner goals go to ~0. It cannot
  go on until that is understood.
- The claim zone does its job past its line (12–15 m: 4 %, real 0 %), and the keeper's call trims him everywhere a little.
  Neither touches the 6–9 m band — **he takes 34–39 % of crosses landing 6–9 m out against a real 9 %**, and that band is where
  38 % of crosses land. Every arm keeps the keeper at 2.5–3× his real share.
- Cross goals stay at their real share (0.84–1.05×) in every arm; total goals fall to 3.6–4.0 (real 2.70).

Nothing goes on. **Next:** the keeper's catch reach close in — the trace has him taking crosses 2.6–3.0 m up, and his catch
height (`kKeeperReachZ` 2.2 m, `catch_z_m`) and lateral reach on a ball in the air are not from data yet. Then re-measure the
6–9 m band.

**The keeper and the cross, from tracking** (12/02, `game/scripts/benchmarks_tracking_keeper_cross.py`, DFL 7 matches,
134 crosses into the box — a cross: off the ground in the attacking third from 13.84 m+ wide, over 3 m, met or coming down in
the box; first to it = the first player within 1.5 m while it is under 3.2 m):

| | real (DFL) | real (StatsBomb) | sim |
|---|---:|---:|---:|
| keeper first | 9.0 % | 11.0 % | 27–43 % |
| outfield first | 62.7 % | 60.3 % | 28–44 % |
| keeper off his line at the kick (med, p25–p75) | 2.2 m (1.8–2.8) | – | 3.0 m (2.4–3.6; 17 crosses, 2 traced matches) |
| keeper first: how far he went (med) | 3.7 m | – | 5–8 m (7 traced) |
| keeper first: ball height | 2.8–3.0 m (the cut-off is 3.2) | – | – |
| keeper's share, met 0-3 / 3-6 / 6-9 / 9+ m | 50 / 14 / 5 / 0 % | 42 / 29 / 9 / 1 % (yd) | 60 / 42 / 39 / 8 % (zone 8.2 m) |

So his reach is not the excess: real keepers take crosses at about 3 m, above the engine's 2.2 m catch height. What is over is
how far he goes and where: real keepers take almost nothing landing past 6 m. Next arms: the claim zone at 6 m, alone and with
the keeper's call at 20 ticks; then his depth at the kick (2.2 m real) if he is still over.

**Claim zone at 6 m, its leak, and the keeper's depth** (12/02). The 6 m zone first left the keeper chasing anyway: when no
outfielder got there inside the read's horizon he kept the ball and ran 7–10 m out (24 of 42 crosses aimed 6–9 m out touched
8 m+ out). Fixed (3db4f093): outside his zone our nearest outfielder goes. Re-traced, 93 % of his cross touches are inside 6 m.
New switch `physics.keeper.cross_depth_m` (4ad876f8): their man on the ball wide inside 35 m of our line → he stands N m off
his line (real 2.2 m, DFL). 40 matches an arm, all with the cross landing spread:

| arm | goals a match | keeper first: crosses | outfield first | keeper's share 0-3 / 3-6 / 6-9 / 9-12 m | corner goals | cross goals (share) |
|---|---:|---:|---:|---|---:|---:|
| **real** | **2.70** | **11.0 %** (DFL 9.0) | **60.3 %** (DFL 62.7) | **42 / 29 / 9 / 2 %** | 12.6 % | 1.00× |
| read_header + zone 6 (leak) | 3.70 | 27.4 % | 49.2 % | 56 / 51 / 31 / 13 % | 0 | 0.96× |
| read_header + zone 6 (leak) + call 20 | 3.92 | 24.4 % | 50.4 % | 52 / 39 / 28 / 10 % | 0 | 0.91× |
| read_header + zone 6 (leak) + depth 2.2 | 3.85 | 26.4 % | 47.7 % | 58 / 39 / 29 / 12 % | 2 | 0.92× |
| read_header + zone 6 (fixed) | 3.90 | 29.0 % | 42.7 % | 74 / 38 / 34 / 18 % | 1 | 0.94× |
| **read_header + zone 6 (fixed) + depth 2.2** | 3.90 | **22.4 %** | **56.1 %** | 48 / 38 / 24 / 13 % | 0 | 0.77× |
| zone 6 (fixed) + depth 2.2, no read_header | 4.58 | 33.5 % | 40.1 % | 81 / 54 / 34 / 13 % | 3 | 1.01× |

(Shares by band are by where the cross was aimed. Arm-to-arm noise at 40 matches is a few points.)

**What it says:**

- With the leak fixed the keeper no longer comes out — but he still ends up with a quarter of the crosses aimed 6–12 m, inside
  6 m, a median 2.7 s after the kick (real keeper claims 1.8 s): **nobody met the ball where it came down**, it dropped,
  bounced and ran on to him. Real: 3.7 % of crosses reach nobody (DFL). So what is left over is the outfield, not the keeper.
- The best arm (header read + zone + depth) has outfield first at 56 % (real 60) and the keeper at 22 % (real 11). It still
  needs the header read, and with it corner goals stay at ~0 in every arm.
- Nothing goes on yet. **Next:** (1) who is in the 6–12 m band when a cross comes down, sim v DFL — why neither side's
  outfielders meet it there; (2) why the header read kills corner goals.

**Who is in the box when the cross comes down — the real cause** (12/02; `game/scripts/benchmarks_tracking_cross_drop.py`,
DFL 7 matches, 133 crosses, v the sim's new `GAME_CROSS_TRACE`, 16 matches an arm):

| at the moment the cross comes down through 2.4 m in the box | real (DFL) | sim, switches off | sim, best switches |
|---|---:|---:|---:|
| defenders in the box | **6.8** | 2.1 | 2.4 |
| attackers in the box | **4.3** | 0.8 | 1.2 |
| nearest defender to the ball (med) | **1.1 m** | 5.4 m | 3.1 m |
| nobody within 3 m | **11 %** | 69 % | 46 % |
| deepest / 2nd / 4th / 6th defender off the line (med) | **5.5 / 6.5 / 8.6 / 11.5 m** | 13.5 / 16.2 / 19.1 / 23.1 m | – |
| deepest / 2nd / 4th / 6th attacker off the line (med) | **6.2 / 7.5 / 11.7 / 18.2 m** | 17.9 / 20.6 / 28.7 / 36.8 m | – |

And why: **where the cross is hit from** (m off their line; real = StatsBomb PL 15/16 open-play high crosses into the box):

| | 0-6 | 6-12 | 12-18 | 18-24 | 24-30 | 30-36 | 36+ | med |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **real** (5,427) | 19 % | 24 % | 20 % | 19 % | 14 % | 4 % | 0 % | **13.6 m** |
| sim (149) | 1 % | 7 % | 19 % | 15 % | 19 % | 21 % | 16 % | 26.3 m |

Our crosses are hit from twice as far out. With the ball 25–40 m off their line the defending line is still at the edge of
the box (the spot table goes by the ball's depth — right for where the ball is), the attackers can't be beyond it (offside),
so the cross flies over everyone into the space behind and runs on to the keeper. The harness's own lines say the same:
**free carries in the final third 12.8 a team-match v 56.2 real** (own third 42 v 54, middle 80 v 123), and spells reaching
18-35 m go on into 0-18 m 40 % of the time v 61 % real (FUNNEL). The man on the ball in the last 35 m releases it too soon —
he does not carry toward the byline. The keeper switches were treating the symptom.

**Next:** the carry-or-release choice in the final third (real carries 4.4× ours), measured by where crosses are hit from,
the FUNNEL 18-35 → 0-18 step and the cross-drop table above; then re-measure the keeper's share with the switches off.

**One step further up** (12/02): not the carry itself — a sim carry in the final third is as long and as fast as a real one
(3.4 v 3.8 m, 1.38 v 1.48 s). (The harness's "pressed" split — 78 % of our final-third spells v 42 % — is not like for like:
ours is "an opponent within 2.5 m at any point", StatsBomb's is its under-pressure flag; on the DFL cut our carriers are pressed
*less* inside 18 m, 24 v 41 pressures a team-match.) What holds on every cut is that **we have the ball wide near their box
half as often** and do less with it there (PASS POLICY as played v `benchmarks_statsbomb_passes.py`, a team-match):

| from | real passes | ours | real: on wide (18-35 wide) | ours | real: back (35-52 wide) | ours |
|---|---:|---:|---:|---:|---:|---:|
| 18-35 m wide | 36.0 | 20.8 | 33.9 % | 19.3 % | 12.4 % | 20.5 % |
| 0-18 m wide | 19.0 | 10.0 | – | – | – | – |

Real crosses come mostly from 0-18 wide (29 % of its 19 passes = 5.6 a team-match) — the phase where the wide men work it to
the byline together (overlap, one-two, the full-back on the outside). Ours rarely reach it, so their crosses go in early from
18-40 m. FUNNEL agrees: 18-35 → 0-18 40 % v 61 %. **Next:** that phase — why a spell wide 18-35 m out goes back instead of on
(who is there to play it to on the outside, the overlap's timing), measured by this table, FUNNEL and where crosses are hit from.

**On the tracking cut it is not "half as often" — it is the middle** (12/02; `game/scripts/benchmarks_tracking_flank.py`, DFL 7
matches v the sim's new `GAME_FLANK_TRACE`, 16 matches, both on the same cut: 5 Hz, the side in possession's nearest man
within 1.5 m, ball under 1 m and slower than 8 m/s — on this cut the harness's total spells match real, 635 v 640). A first
pass used the engine's owner for the sim and showed half the spells; that was the definition, not the football.

Our man on the ball wide 18-35 m off their line — who is around him, and what he does:

| | real (DFL) | sim |
|---|---:|---:|
| spells there a team-match | 40.2 | 35.5 |
| a mate outside him (overlap) / free | 45 / 41 % | 48 / 37 % |
| a mate down the line / free | 50 / **35 %** | 43 / **24 %** |
| ball-side full-back ahead of the ball, med | −8.4 m | −12.1 m |
| kept it, med / went 5 m+ toward the byline | 1.4 s / 18 % | 1.0 s / 17 % |
| next man on it: 0-18 wide / inside / back / lost | **9.2** / 4.1 / 13.9 / 23.1 % | **6.5** / 7.8 / 11.5 / 25.7 % |

Spells a team-match by zone (W = 13.84 m+ off the middle, C = central; m off their line):

| | W52 | C52 | W35 | C35 | W18 | C18 | W0 | C0 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| real | 138.6 | 115.2 | 59.1 | **20.7** | 40.2 | 14.7 | **18.3** | 6.9 |
| sim | 111.2 | 124.9 | 62.2 | **45.7** | 35.5 | 23.2 | **13.8** | 8.7 |

and from the middle of their half (C52) the next man on it: real back out wide (W52) 30.8 %, forward through the middle (C35)
1.7 %; ours 17.1 % and 6.1 %.

**What it says:** the wide man near their box is there nearly as often as real and does nearly the same with it; the support
round him is near real, his man down the line a little more often marked. The big miss is **where the attack goes from the
middle of the pitch**: real sides recycle the ball out wide and go down the wing (central 35-52 m holds 21 spells a
team-match); ours go straight up the middle (46, 2.2×), and reach the byline zone 25 % less (13.8 v 18.3). The pass-event cut
(PASS POLICY, 20.8 v 36.0 passes from 18-35 wide) counts passes, not presence: our wide man there passes less often per spell
(he crosses, shoots or loses it instead). **Next:** the middle-third choice — from central 35-52 m, why ours play forward
through the middle (6.1 % v 1.7 %) and rarely back out wide (17 % v 31 %): who is open centrally v wide at that moment.

**From the middle: not the choice, the lofted ball, and still the ground ball** (12/03). The whole zone-to-zone table on the
tracking cut (`benchmarks_tracking_flank.py` MOVES, DFL 7 v sim 16 matches) puts the miss on the central man around halfway
(C52, 52 m+ off their line): next man on it back out wide 30.8 % v ours 17.1, through the middle 1.7 v 6.1, **he keeps it 11.8 v
2.9, they get it 8.5 v 16.6**. The pass policy is not the cause: as played, its rows from midfield are StatsBomb's zone for zone
(52-70 centre → the same 37.1 v 35.8 %, → 35-52 wide 11.9 v 12.0; §8.354–8.360 fixed those). What is off is how many fail —
**midfield passes not completed 48.5 a team-match v 32.5** (§8.333, kicks 35-70 m off the line attacked), most of it in the air:
high tried 44.8 v 29.4, lost 25.6 v 15.1; the square high ball 17.1 / 8.6 v 9.5 / 3.0.

Why: `physics.pass.high_risk_weight` is 1 in the DB (mig 1645, fitted on own-third long balls — "if in doubt, kick it long"; those
are still real, 18.8 tried / 13.5 lost v 18.8 / 12.9). A high ball the read says they win kept its whole share while a ground one
kept 0.25, so where the ground lanes were shut the mix went to the air. New `physics.pass.high_risk_mid` (the passer 35 m+ off
both lines; 0 = as before, byte-identical). 16 matches an arm, a team-match:

| | base | 0.6 | **0.35 (mig 5303, on)** | real |
|---|---:|---:|---:|---:|
| midfield high passes tried / lost | 44.8 / 25.6 | 37.2 / 20.3 | **32.1 / 16.7** | 29.4 / 15.1 |
| … square high tried / lost | 17.1 / 8.6 | 14.4 / 6.5 | 13.0 / 6.3 | 9.5 / 3.0 |
| midfield ground passes tried / lost | 188.7 / 22.8 | 207.3 / 24.0 | 218.9 / 25.3 | 182.9 / 17.4 |
| midfield passes not completed | 48.5 | 44.3 | 42.0 | 32.5 |
| aerial duels a match | 57.4 | 52.2 | **41.7** | 44.1 |
| passes completed | 75.5 % | 77.2 % | 78.3 % | 77.5 % |
| goals a team-match | 2.38 | 2.34 | 2.53 | 1.35 |
| C52: lost / back out wide (tracking cut) | 16.6 / 17.1 % | 15.9 / 17.6 | 16.1 / 19.2 | 8.5 / 30.8 |

On at 0.35: the high ball from midfield, aerial duels and completion come to real. It is not the giveaway in the middle: the
volume goes to the ground (+30 tried) and those are lost instead (25.3 v 17.4; charged down within 8 m ~3× real since §8.340),
and C52's losses do not move. **Next:** the ground ball lost from midfield — who cuts it, from where, at what point of its
path (§8.334 PASS READ BY BAND on this base), and the central man's hold (kept 2.9 % v 11.8): real ones keep it when the pass
isn't on; ours play the pass the read calls theirs at 0.25 of its share.
