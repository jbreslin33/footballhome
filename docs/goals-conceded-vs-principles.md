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
