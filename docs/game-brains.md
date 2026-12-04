# Game brains: football itself, the coach, the players, the match

Design for how the game engine thinks. Written 2026-11-29 from a working session with the owner (James) while
watching the live game. **No code has been written to this design yet.** It sits on top of
[taxonomy-one-system.md](taxonomy-one-system.md) (concepts ⇄ engine) and [machine-sync-plan.md](machine-sync-plan.md)
(machines generated from the DB) and changes what the machines mean.

Why it exists. The owner, watching Liverpool v Leicester: *"its just so hard to tell what is going on"*. The HUD drew an
orange line from Firmino to Kanté (his "man") when the plan's real job was a cover shadow, and when the ball was already
behind Firmino. The brain on screen was a mix of our analysis of a player and what a player decides. This document
separates them.

---

## 1. Four layers

```
   THE COACH (live)  ←→  THE GAME MODEL ("the coach's perfect game")
                      ↓ taught before · called during
   22 PLAYER BRAINS   each his own: perception · pieces held · instinct · body
                      ↓ act inside
   ═══════════════════════════════════════════════════════════════════
   FOOTBALL ITSELF    pitch · ball · Laws · physics · time · geometry
```

> "football itself will always exist in this but football is all these things too" (owner)

What happens on the pitch **emerges** from all of it: each player's brain meets his teammates' brains (who hold
different pieces) and the opposition's brains, model and coach. Nothing above the players moves a player directly.
That keeps the 11/27 decision: **no team brain**. The coach is the only team-level mind, and he acts only *through*
players.

---

## 2. Football itself

Everything true whether anyone sees it or not: where every man and the ball really are, who is really nearest the ball,
where the offside line is, where a man's cover shadow really falls (a wedge cast from the ball through his body, on the
ground; every man casts one at every moment, it is just a question of what it blocks), the Laws and the clock.

- In the engine: the World, the Laws code, the geometry helpers.
- On the HUD: the **Really** column.
- Measured in real matches by StatsBomb events and DFL / SkillCorner / PFF tracking. Those numbers are what real human
  brains produce inside the same football, which is why they are the right test for ours.

---

## 3. The game model: the coach's perfect game

> "i heard a game model described as the coaches perfect game" · "that also means the players will never be able to do
> it in full" · "some may only see pieces of it" (owner)

The game model is the coach's idea of how his team should play (the tactical-periodization sense of the term, the method
associated with Vítor Frade). It is made of **pieces**: one piece = *in this situation, this player does this*.
Examples: "closed ball, their full-back facing his own goal on the touchline → trap him", "far side → tuck in, see your
man", "their 6 receives facing our 10 → the 9 comes back through him".

- A model has a size and a quality. Klopp: hundreds of coherent pieces. A youth coach's model may be a handful, and some
  may be wrong or contradict each other ("always press" and "never leave your position"). A good U8 coach picks three
  pieces **on purpose**. Small is not the same as bad.
- **No team ever plays its model in full.** Perception is limited, understanding is partial, bodies tire, the
  opponent has a model too, and the ball bounces. The honest question is never "did they play it?" but *how close,
  where did they miss, and why*.
- Where it lives today: the 🗺 Game models and 🧱 Classes tabs (plan classes, slot classes, their vars and methods,
  `game_team_plan`), `club_game_model`, the tactic plans.

---

## 4. The coach (live)

> "a coach game model (coach brain), coach himself to make calls and changes" · "klopp very involved" (owner)

A brain of his own, with his own read of the match (which can be wrong). Four dials:

| Dial | What it is | Klopp | Ranieri, Leicester 15/16 | Low-level youth coach |
|---|---|---|---|---|
| **Model** | how many pieces, how good | large, coherent | small, clear | a handful, some wrong |
| **Teaching** | how well pieces get into players' heads before the match | very high | good on the few he chose | low |
| **Calls** | quality of his reads and changes during the match | high | selective | noisy |
| **Involvement** | how often he intervenes | constant | low | constant shouting |

A call ("push higher", "9, press their centre-back", a sub, a half-time shape change) reaches a player only if he
**hears** it (distance from the touchline, noise) and **heeds** it (some tune the coach out). Too many calls can overload
a player who holds few pieces. Today a team's plan is fixed at kickoff, so the live coach is new.

---

## 5. The player brain

> "i think a players perception is unique to him" · "so even on a team that is coached he may be clueless" (owner)

Each of the 22 is his own:

```
 FOOTBALL ITSELF ──► his PERCEPTION ──► his SITUATION ──► which PIECE fits? ──► ACTION ──► his BODY does it
                     (profile)           (state)           held → the model's       (or can't)
                                                           none → his INSTINCT
                                                           + the coach's calls he heeded
```

### 5.1 Perception profile: the same words, his own values

| Part | Varies by player | The owner's striker who "does nothing when their CB has the ball" |
|---|---|---|
| What he looks at | how often he scans, what he notices | the ball only |
| Speed and accuracy | read delay, how often he misreads | late to notice the ball is at their CB |
| His thresholds | what "near" means to him, what "closed" means | "near" = 5 m, so the CB at 12 m is "not mine" |
| His bias | eager, cautious, lazy, brave | waits for someone else to go |
| His own rules | habits from before, which may not be the model | "strikers don't defend" |

Defaults come from position and ratings (anticipation, pressing, positioning, stamina; `game_team_ratings`). Real
players get coach-set overrides. Pro players get values estimated from tracking (how early real men react, how far
"near" is). The shared vocabulary is what lets a coach talk to him and lets us compare him with the model.

### 5.2 The situation is the state; Pressure, Cover and the rest are actions

> "i feel like pressure, cover for sure. but even those are actions" (owner)

**His state is the situation as he perceives it.** For a defender, these reads:

| Read | Values |
|---|---|
| Ball relative to me | nearest · near, a mate is on it · far · past me |
| Open or closed ball | closed (carrier pressured, can't play forward / long) · open |
| Carrier facing | our goal · sideways · his own goal |
| Where the ball is | their third · middle · our third; wide · central |
| Numbers at the ball | we're up · even · down |
| My man | near · far · free · none |
| Space behind us | lots · little |
| The moment | settled · we just lost it · their restart |

**What he does about it is the action**: the principles of defence and the actions under them (§6). The usual pairing:
nearest → Pressure, near → Cover, far → Balance, past me → Recovery. A model or a player can pair them differently,
and that is where the football is:

| Situation he reads | Usual | Different | Why |
|---|---|---|---|
| Ball past me | Recovery | Pressure from behind | the 9 trapping their 6 with our 10 ("a 9 double teaming the 6 with the 10") |
| Nearest | Pressure | Hold / delay | outnumbered, or behind the line of engagement |
| Far | Balance | Pressure (jump) | a trigger: the square pass; the far winger jumps |
| Nearest | Pressure | Nothing ⚠ | the owner's striker |

The academic name for "what a situation offers this player, given what he perceives" is an **affordance** (Gibson); it
underpins the constraints-led coaching approach.

### 5.3 Assimilation: which pieces he holds

The model is taught; what gets into his head is his. Per piece: held or not, and how well. Some players take most of it,
some only pieces, some ignore it completely, depending on level and game IQ. Pieces grow with repetition (training,
matches, being told) at a rate that is his own. Today `game_slot_understanding` already counts cards known per player
per plan and names his weakest. It is shown but drives nothing yet.

### 5.3b Where his pieces come from, and how they change

> "principles of play (prob ignored by most players), amalgam of game models (prob ignored by most), this coach game
> model … players previous knowledge, players interpretation of this coach game model" · "players drift into and out of
> what you want over time. some stay that way and others stabilize. some do it at first then revert to previous
> knowledge" · "like this is something hard to break out of this player lol" · "players can also be rated on their
> ability to learn" (owner, 11/29)

**Sources**, each a class of its own, all feeding one array per player:

| Source | What it is |
|---|---|
| Principles of play | universal; rarely thought about, baked into everything |
| The amalgam of game models | football's common sense in this league / country |
| This coach's model | **stated** (the whiteboard) · **taught** (how well each part gets across; coaches differ by part) · **stressed** (what he really emphasises, which can differ from the stated model) |
| Previous knowledge | earlier coaches, academy, country; the pieces he arrived with |
| Interpretation | his reading of this coach's model: what he thinks the coach wants |
| Teammates | the captain and senior players teach and enforce pieces; pieces spread through a squad |
| Buy-in | knowing a piece is not accepting it |
| Match state | score, minute, fatigue: protecting a lead in the 85th bends everyone's model, the coach's too |

**Per piece, per player, three numbers:**

- **mastery**: how well he executes it,
- **strength**: how entrenched it is, how hard to break out of ("hard to break out of this player"),
- **priority**: how much it matters to him when pieces compete.

**A piece in his head has states** (a machine per held piece):

```
 unknown ──taught──► learning ──► holding ──► stable
                        ▲             │
                        │             ▼  (stress, fatigue, no reinforcement, old piece stronger)
                        └─relearn── reverting ──► back to the old piece
```

Drift over time: each training session or match is an update. *taught × stressed × his learning ability × buy-in*
raises the new piece's mastery and strength; a conflicting old piece weakens slowly. Under pressure the more
entrenched piece wins, which is reversion. Some players stabilise on the new piece, some never take it, some take it
and slide back.

**Player ratings for learning:** learning ability (how fast pieces grow), openness / buy-in, stability (how well a new
piece holds under stress).

**The engine still reads one array** (piece, mastery, priority, after the merge). The sources stay in the DB so a
behaviour can always be explained ("he man-marks: his previous coach taught it; his interpretation of the zonal model
hasn't replaced it"). The merge is where the sources meet: buy-in, taught, stressed, time at the club, teammates.

**At Premier League level** (the realism target) the default "holds everything" *is* PL level, so gaps are small and
specific: one weak or missing piece, partial mastery, a season-long learning curve. The real 2015/16 test: Liverpool
under Rodgers then Klopp (from October 2015), same squad, a new model, learnt over months.

### 5.4 Instinct

What runs when no piece fits: follow the ball, stand still, drop, chase the nearest shirt, hold his spot. Every player
has one. A clueless player on a well-coached team = few pieces + a bad instinct.

### 5.5 Body

What he can actually do: ratings, fatigue. "He knows the job and can't get there" in the 80th minute is the body, not
the brain.

---

## 6. Defending vocabulary

### 6.1 What is universal

From the principles register (`game_principle_popularity`, 38 sources, built 11/26), defensive principles by the number
of sources that name them:

| Principle | Sources | Ours |
|---|---|---|
| Concentration (compactness) | 21 | a team quality, shown on the team strip; each man's Balance includes "tuck in" |
| Delay | 19 | **Pressure** |
| Balance | 15 | **Balance** |
| Depth | 15 | **Cover** |
| Immediate regain | 11 | Pressure in the just-lost moment |
| Control and restraint | 4 | how Pressure is done |
| Recovery | 2 | **Recovery**. Rarely a principle elsewhere (usually a moment), kept because a man the ball has passed really does think differently, and it is where strikers switch off |

The core every federation repeats is the English school's five (delay, depth, balance, concentration, control and
restraint, in the coaching books of the 1960s–70s); the Iberian school adds the moments.

### 6.2 The four, as the owner defined them

- **Pressure**: on the ball, or on the man about to receive it. Can be two men (the trap: one in front, one from behind).
- **Cover**: "either side of pressure". Goal-side, off one shoulder, at an angle; at most one each side; the touchline
  can be the other side, so the centre-back sliding behind his full-back is the inside cover.
- **Balance**: "anything not in ball area … in case of switch or through ball or back pass". It does not add to the
  ball; it guards the escapes: the switch, the ball in behind, the back pass / reset, the runner, the box.
- **Recovery**: the ball is past him. Back to his spot, back with his man, or back *through* the ball.

### 6.3 Cover shadow, the worked example

> "everyone technically has a cover shadow at all times its just what its blocking" · "it really is the player doing
> something deliberate" · "and is it effective" (owner)

- The **shadow** is football itself (§2): a wedge from the ball through him. In his brain it is a *read*: "Kanté is in
  my shadow" / "empty grass".
- **Cover-shadowing** is deliberate: an action under Pressure (the press angle: curve so the pass behind him stays
  hidden) and under Balance (screen a pass on purpose: cut the back pass, cut the switch). The class says **who**
  (`game_class_methods` method `angle`, 40 rows today; Klopp's false 9 → their 6, the ball-side one of two).
- **Effective?** Per spell: kept hidden and the carrier went elsewhere (working), the ball got to him anyway (beaten),
  or the shadow was on someone never going to be picked while his own man was free (wasted). Over a match: time hiding,
  passes into the target hidden vs not. **In real football:** measured on StatsBomb 360 freeze frames (how much a
  defender's shadow cuts the chance a pass goes to the hidden man, and its completion). That number is the engine's
  value; nothing moves until it is measured.
- The engine today uses a fixed 1.2 m strip (`ai/concepts/CoverShadow.hpp` `body_m`); a real shadow widens behind him.
  The 360 measure settles the shape.

### 6.4 The catalogue

The 🛡 Defending tab on #football-taxonomy (mig 5117/5118): category → job → action, 76 actions (8 exotic), every
defending concept sorted under one (the migration refuses an unsorted one). Under this design its four columns are the
**actions** grouped by the situation they usually answer; the reads of §5.2 go above them.

---

## 7. The gap: what the HUD and the reports show

Per player, per moment:

| Column | Source |
|---|---|
| **Really** | football itself (§2) |
| **Plan says** | the model's piece for his slot in this situation |
| **He sees** | his perceived situation (§5.2) |
| **Doing** | his action |

Firmino in the frame that started this: *He sees: ball past me · Doing: getting back · Plan says: screen their 6 —
not possible, ball behind him.* The owner's striker: *He sees: CB has it, 12 m, "not near me" · Plan says: PRESSURE ·
holds the piece: ✗ → instinct: stand still ⚠ (missing piece)*. The reason matters because it is coached differently:

- **misread** the situation (perception),
- read it right, **missing piece** (understanding),
- holds the piece, **chose not to** or couldn't (bias, body).

Not every gap is bad: **mistake** (off the model, worse) vs **improvisation** (off the model, it worked).

Reports: how close a team plays to its own model, per player ("Pressure when nearest: 20 %, model says always"), per
piece ("cut the back pass 70 %, the switch 30 %"), per team. Realistic adherence is bounded by the pro data; semi-pro is
always worse (standing rule).

---

## 8. Tests of the design

Each must **emerge** from brains + model + football itself; none may be coded as a behaviour.

1. **U8 swarm ball.** A tiny model, kid brains (short "near", slow reads, instinct = chase the ball) → everyone on the
   ball, nobody covers.
2. **Klopp's press.** Big model, high teaching, pro brains → traps that work when both men hold the piece and fail
   when one doesn't.
3. **The owner's striker.** One man with a missing piece on a coached team → stands while their CB carries.
4. **Leicester 15/16 v Liverpool 15/16.** Small clear model + freedom v big drilled model, both winning in their own way.

---

## 9. What exists, what is new

| Part | Today | New |
|---|---|---|
| Football itself | World, Laws, `Recognize.cpp` geometry (layers from true positions), shadow strip | shadow wedge as a read; the Really column |
| Game model | plan / slot / player classes, vars, methods, `game_team_plan`, game models tab | pieces as situation → action rows per slot |
| Coach (live) | none; plan fixed at kickoff (`GameServer::applyPlans`) | an agent: read, calls, changes, 4 dials |
| Perception | per-man possession read with delay (`PlayerAgent::read`, `physics.phase.player_react_s`) | the full read set (§5.2) with a per-player profile |
| Assimilation | `game_slot_understanding` (display only) | held / not per piece, drives the choice |
| Instinct | none (every man runs the full engine) | per-player fallback |
| Machines | Role (1st/2nd/3rd/4th+/recovering) labelled from true positions; ~20 defending machines (`Machines.gen.hpp`) | situation machine = his perception; action machines under it; Role labels become the Really column |
| HUD | machines by layer, plan lines, orange link | Really / Plan says / He sees / Doing + why; shadow wedge; orange link removed |

---

## 10. Build order (proposed)

1. **Agree the vocabulary on the page**: reads above, actions below, on the 🛡 Defending tab. The owner argues the list.
2. **His situation as a machine**: the defender's reads computed per player through his perception profile (defaults
   from ratings; all men alike at first, so the game is unchanged). Labels only.
3. **Really / Plan says / He sees / Doing** on the HUD, with the gap reason. Remove the orange link; draw the shadow
   wedge.
4. **Pieces drive the choice**: held → the model's action, not held → instinct. Understanding values start at "holds
   everything" so the harness is unchanged, then lowered per level.
5. **Cover shadow measured on StatsBomb 360**, then the deliberate cover-shadow action uses that number.
6. **The live coach**: a half-time change and one in-game call first.
7. **The attacking side** with the same pattern (on the ball / support / stretch / rest defence / join).
8. **Tests §8**, the U8 one especially.

Every step keeps the standing rules: the engine and the page stay in sync (`gen_machines.py`, strict checker), words
and numbers live in DB rows, realism is judged on the full scorecard, ≤4 harness runs at once.

---

## 10b. Implementation: arrays of pointers to classes

> "an array of pointers to concepts or prob better yet classes" · "this would take a while but that is ok — the game
> would still be playable as its built" (owner)

**One library of classes; every brain holds pointers.** Each football idea is written once as a class (recognise →
choose → execute). A game model, a coach and a player each hold an array of pointers to the classes they have.

```
 THE LIBRARY OF CLASSES   Press · CoverShoulder · TuckIn · StepUp · TrapFromBehind · CutBackPass · …
                          + the wrong ones: DiveIn · BallWatch · FollowMyManAnywhere · StrikersDontDefend
        ▲ pointers          ▲                 ▲                  ▲
 Simeone's model        semi-pro model     youth model       a player's head
 [~95]                  [~8]               [1–2]             [the ones HE holds]
```

- **A piece = a class + the holder's settings + its situation.** Simeone's "centre back steps up only 2–3 yards when the
  forward drops" = `StepOut` with `step_m` 2–3, trigger "forward drops", vs a 4-4-2. Klopp's version: same class, other
  settings. Subclassing, as slot variants already extend generic slot classes.
- **One definition, many holders.** Fix a class and everyone holding it improves.
- **Set arithmetic.** Missing pieces = model − player; what a team holds = the union of its players; "nobody holds
  TrapFromBehind" falls out.
- **Wrong beliefs are classes too** (§6 beliefs). Coaching one out = swap the pointer.
- **The brain loop:** walk *his* array → pieces whose situation matches what *he perceives* → highest priority → act;
  nothing matches → his instinct (also a pointer).

```cpp
struct Holding     { const Piece* piece; Fixed64 mastery; };    // how well HE holds it
struct PlayerBrain { std::vector<Holding> pieces; const Piece* instinct; Perception profile; };
struct GameModel   { std::vector<const Piece*> pieces; };       // Simeone ~95, youth 1–2
```

DB, normalized: `piece` rows (class + settings + situation; Simeone's 95 book patterns already carry situation,
trigger, outcome, vs formation and roles), `model_pieces (model, piece)`, `player_pieces (player, piece, mastery)`.

### Always playable

The game is never broken while this is built:

1. **Today's engine is everyone's starting array.** Every player begins holding every behaviour the engine has now, so
   the first steps change nothing; harness goldens unchanged.
2. **One class at a time:** wrap an existing behaviour as a class, point the arrays at it, goldens unchanged, commit.
3. **Only then do arrays differ** (Simeone's model on a team, a youth model, the striker without `Press`), each judged on
   the full scorecard like any other change.

First concrete step when the owner says go: load Simeone's 95 defending patterns (library book 6) as pieces pointing at
our classes. Every pattern with no class to point at is a class we do not have yet.

### Player beliefs about defending

What a player thinks defending *is* decides what he even looks at: "win the ball" (dives in), "don't let him past"
(contains, never wins it), "my man" (follows him anywhere), "stay in my position" (never helps), "it's the back four's
job" (the striker), "get behind the ball". Two kinds of wrong: **wrong against football itself** (ball-watching, not
goal-side, diving in at the box) under any coach, and **wrong only against this model** ("my man" under a zonal coach,
fine under a man-marking one). The second is a mismatch, not a bad player. Beliefs are classes in the same library.

### Mined pieces, both sides (migs 5129–5139)

Every 2015/16 manager spell's defending patterns are mined from the StatsBomb events (`game/scripts/mine_manager_patterns.py`):
same situation (their man's position · zone · lane · just won / settled) → same response within 3 s.

- **More** (mig 5129): a press / tackle / interception by one of our positions ≥ 10 times and ≥ 1.5× the league rate → engine
  action GO (our man of that role goes). "Nobody goes" ≥ 1.25× → HOLD.
- **Less** (mig 5138, 11/30): a press the league would make ≥ 10 times at this side's volume, made at ≤ league ÷ 1.5 → engine
  action LESS: if the man picked to press is of that role he stands off for 3 s [behaviour: piece_data_less]. Judged on the
  ENGINE's groups (holding + central midfielder one, winger + wide midfielder one): on the fine groups Spurs (wingers) came
  out "less" on wide midfielders and cancelled their own winger GO piece.
- **Fit** (`fit_piece_p.py`, migs 5136 / 5139): each piece's p closes the gap from the club's engine base (harness, pieces off)
  to the engine league rate × the club's real odds ratio — up for GO, down for LESS.

Result (Spurs v West Brom, 16 matches an arm): one-sided pieces pushed West Brom to press higher (mig 5137 switched them
off). Two-sided pieces are neutral — goals 2.28 → 2.25, shots 13.1 → 11.8, take-on success 51.5 → 56.8 (real 58.7) — but do
NOT separate the sides (their third 44 v 44; real 34 v 29). A deep side's identity is spread over every position, below any
single pattern's bar: it is a TEAM trait (where the side engages, how hard), set from the spell's real profile, with pieces
as the per-situation layer on top.

---

## 10c. The taxonomy map into the engine (plan, 12/03)

> "lets assume the map is correct … we now need to make this synced with the game engine. and turn the taxonomy in db
> into c++ and state machines etc and have it live in game" · "its player brain that is deterministic right? outside
> forces can only influence right?" · "the human part is not a priority it just needs to be able to be done. open
> enough design" (owner)

The 🗺 Map (mig 5265, `game_taxonomy_map()`) lists every category with listed / built / measured counts. Built is
hand-set (`status = 'wired'`) and the machines label rather than decide. The plan closes both, inside the four layers of
§1: **only the 22 player brains decide; the game model, the coach, teammates and calls only change their inputs.**

| Category | Becomes, in the engine |
|---|---|
| Laws, pitch, physics | football itself (World, Laws code) — the same for everyone |
| Moments | each player's **own** read of the phase (delayed, can be wrong) — never a shared team state |
| Brain / machines | his situation machines, read through his perception profile (§5.1) |
| Decisions | pieces: situation (as he sees it) → action |
| Team and group tactics | pieces held by single players that name teammates ("9 presses their CB → I screen the 6"); a trap happens only if enough men hold their parts. No team code |
| Formations, roles | the reference spot and job each man holds |
| Styles, game models | which pieces each player is taught, and their settings (influence) |
| Coach, calls | heard and heeded or not (influence, §4) |
| Techniques, ratings | execution: his body, his ratings |

**The seam (open for humans).** Every piece ends in the same `core::Intent` a human sends (PROTOCOL.md §4). A human
holding a slot replaces only *decide*: perception and recognition still run on him (so the HUD can show Situation / Model
says / You did), technique and body stay his ratings. Rules this gives every piece: it outputs an Intent, never a
position; it reads only what its player perceives and calls he heard, never another brain's state (an AI teammate cannot
know a human's plan). First cut shipped 12/03: 🎮 TAKE OVER on the game page (input.js, mig 5343).

**Slices** (each keeps the goldens until a change is meant, judged on the full scorecard, old code deleted when wrapped):

1. **Registry** (done 12/03, a734152b). `gen_machines.py` → `gen_taxonomy.py`: generated ids for every category; C++ classes register against
   them (a renamed row breaks the compile); the binary dumps its registry into `game_engine_registry`, and the Map's
   built counts read it. The checker adds the two seam rules above. Clears the `pending` tags, `unnamed` and `fudge` rows.
2. **His perception.** The situation machines computed per player through his profile (all men the defaults first:
   game unchanged). `Recognize` from true positions stays only as the Really column.
   **12/03, first part done (mig 5346):** his own copy of whose ball it is — he notices a turnover by field of view,
   nearness or a mate's call, fitted to DFL turn reaction (game/CONCEPTS.md brain slice 2). Next in this slice: his
   situation machines read through what he has seen, not the truth.
   **12/04 (mig 5347):** the fast tail — his reaction drawn per turn and per man (DFL: mostly the moment, a third the
   man); within 1 s near the ball 9 → 15 % (real 20). Past 10 m the floor is his pace after the read, not perception.
   **12/04 (mig 5350), slice 3's first decision:** past 10 m the gap was who goes at all — caught ahead of the ball, real
   forwards stay up (ST 43 %, AM 32, wide 20 do not run home in 5 s; ours 8-12 %). When his read turns, a forward ahead
   of the ball draws by role whether he stays up as the outlet (`physics.recover.stay_up_*`): ST 12 → 39 %, AM 14 → 25,
   wide 8 → 16. A decision made from his own read only, ending in the same hold Intent — the seam rules hold.
   **12/04 (mig 5351):** goal-side men ran home in a burst (peak 2.1-3.1 m/s v real 1.6-2.0) — the get-back ease 2.5 → 5 s
   and an ease inside the danger zone (2 s). Owed: marking men's sprints inside 40 m.
3. **Pieces decide** (§10b). Everyone starts holding today's engine; wrap one behaviour at a time, Marking first. Test:
   any one slot driven by recorded Intents, the other 21 still play and the match replays bit-exact.
   **12/04, started (mig 5363):** `game/src/ai/Pieces.hpp` — `Piece` (recognise → the state that executes it, its
   behaviour code), `Holding` (piece + mastery), `PieceBook` (his ordered array, max 8). Out of possession Pick walks HIS
   book (`piece_walk`): first that applies wins, none → instinct (block spot). Everyone starts on today's engine (Press,
   DoubleTeam, Marking), goldens byte-identical. **Marking** is the first piece as its own class (`piece_marking`); Press and
   DoubleTeam sit behind the same interface, to be wrapped next. Brain: `piecesOf` / `setPieces`. Tests
   (test_ai_match): a man without Marking never marks while the rest still do; the seam — one slot played back from
   recorded orders (his decide not asked), the other 21 replay bit-exact (slots 3 and 16, 1,500 ticks).
   Still reading the team's job list: Marking applies when the block has assigned him a man (G5.72) — his own copy of his
   job is CONCEPTS slice 3. Next: Press and DoubleTeam wrapped, books from rows (game model / player pieces), the
   in-possession side (Support, runs) the same way.
   **12/04 (mig 5365): books from rows.** Brain::setModelParams builds each man's book from the pieces he does not hold
   (mig 5125's `game_team_missing_pieces`: a `game_player_pieces` row with mastery 0, or a belief that neglects the
   concept) — every engine piece whose concept he lacks leaves his book: Marking (zonal-marking 189), DoubleTeam (12);
   Press stays the block's close-down rule (190, nobody sent). So a belief like "defending is the back four's job" now
   reaches every piece it names that the engine has. Test: pieces_book_from_missing_rows.
   **12/04 (mig 5367): his copy of his marking job — measured, kept OFF.** `physics.mark.own` = 1: each man picks his own
   man alone (a mate own_margin_m nearer "has him"; else his nearest, his own kept), never the others' picks. New harness
   line MARK OVERLAP v DFL (`benchmarks_tracking_markdup.py`: attackers 15 m+ from the ball, 2+ defenders within 3 m =
   doubled, none within 5 m = free): real box 15.4 % doubled / 21.5 % free, 18-35 m 1.0 / 44.3. Engine 4×90: team greedy
   7.1 / 28.4, own pick 6.1 / 29.3; 18-35 m 2.7-2.9 / 43 both. Own pick does open gaps (marked share in the box 73 → 61 %)
   but the missing box doubling is not assignment duplicates — it is men converging on a dangerous runner (cover, the
   second defender), a piece neither pick has.
   **12/04, the box traced further (no engine change).** Real box doubling is mostly CROWDING: by defending outfielders
   within 18 m of the line, 4 → 7 % doubled, 8 → 23 %, 10 → 42 %. The engine's box holds too few: 0-2 defenders 37 % of
   box-attacker frames (real 9 %), 6+ 26 % (real 53 %). Offside positions are real (2.1 / 3.5 / 8.7 % v 2.2 / 4.2 / 11.8
   by ball band). The back line is RAGGED: deepest to 3rd-deepest gap > 5 m 46 % with the ball 35-70 m out (real 23 %);
   new real line `benchmarks_tracking_lineflat.py` (THE LINE): CB / ball-side FB / far FB m above their line's mean, real
   −1.3 / +1.8 / +0.2 at 35-52 m, engine −1.9 / +1.7 / +1.6; spread 8-12 m v 6.6-9.1 from 35 m out (matches inside 35).
   **Line-hold tried and reverted:** back-line targets set at the line's mean + the real offsets (physics.line.hold) —
   4×90: goals 2.1 → 3.9 a team-match, shots < 12 m 20 → 28 %, box doubled 7.1 → 4.8 %, the gap tail unchanged, and the far
   FB still stood +2.0 (target +0.2). The ragged line is not the spot tables: it is what moves men off their targets
   (the per-role step-ups — block_step_up_deep_wide, wide_up — marking pulls, recovery). Trace those per man next.
   **Traced (THE LINE by job, ball 35 m+):** 70 % of back-line frames are HOLDING, and holders stand well above their own
   targets — CB 4.4 m, ball-side FB 6.8 m, far FB ~7 m — while the targets sit close together. The ragged line is FBs
   trailing their spots further than CBs. shape_tau_back_s 2.5 (v today's 5) tightens it a little (spread 8.0 → 7.1 at 35-52
   m, gap tail 46 → 42 %) but shots < 12 m go 20 → 34 %; holders still trail 2-4 m. Not the pace dial: the spots run away
   toward goal faster than holders follow (tracking lead / the spot's own speed). Open.
4. **Techniques** — the execution layer, 20 → what StatsBomb can measure.
5. **Influence** — game models / styles choose and tune pieces (Simeone's 95 patterns first); the live coach (§4).
6. **Attack, set pieces, calls** in the same pattern.
7. **Humans** beyond the first cut: Situation / Model says / You did on the HUD, calls as buttons, client-side
   prediction, 11 humans v AI, a player-camera view that matches his perception.

## 11. Open questions for the owner

1. Rest defence and Join on the attacking side: states of their own, or part of Balance / Stretch?
2. Set pieces: short-lived states of their own, or Shape until the ball is live?
3. Two players disagreeing (both think they are Pressure): the engine lets it happen and shows it, yes?
4. Where real players' perception profiles are entered: on the player sheet, by the coach?
5. Pressing from behind: any recovering player may choose it, or only when the model says?

---

## Sources and lineage

- Principles of defence (delay, depth, balance, concentration, control and restraint): the English coaching school
  (Allen Wade, Eric Worthington), counted across 38 sources in `game_principle_popularity`.
- The game model as the coach's idea of play; training toward it: tactical periodization (Vítor Frade).
- Affordances, perception as individual: J. J. Gibson; the constraints-led approach to coaching (Davids, Renshaw and
  colleagues).
- Parallel and nested state machines: statecharts (David Harel), already the basis of the machines (11/25).
- The owner's words throughout are from the 2026-11-29 session.
