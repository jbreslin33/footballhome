# Machine / state sync plan — DB ⇄ engine ⇄ page ⇄ HUD

Owner 2026-11-28: *"the db, engine, c++ and states and state machines need to all be put in
sync. then we can edit after"* · *"put all the clay on the table then we will sculpt"* ·
*"sometimes easier to do on fh machines page and sometimes in game with hud — so i need both
in perfect sync"*.

Written from a read-only survey. **Nothing in the repo or the database was changed.**

---

## 1. What is on the table today

|                | Total | Wired to engine | Not wired |
|----------------|-------|-----------------|-----------|
| Machines       | 42    | 23              | 19        |
| States         | 302   | 95              | 207       |

Engine has **16** `MachineId` values (`game/src/ai/concepts/Machines.hpp:55-59`,
`kMachineCount = 16`). The page reads 42 rows from `game_machines`. That gap is the drift.

### By phase (`game_machines.moment`)

| moment              | machines | built (`engine`) | proposal (`design`) | states |
|---------------------|----------|------------------|---------------------|--------|
| `out_of_possession` | 18       | 13               | 5                   | 110    |
| `in_possession`     | 12       | 1                | 11                  | 105    |
| `(none)`            | 7        | 6                | 1                   | 52     |
| `to_defend`         | 2        | 2                | 0                   | 14     |
| `set_piece`         | 2        | 0                | 2                   | 13     |
| `to_attack`         | 1        | 1                | 0                   | 8      |

Note: the transitions are **not** the empty corner — they are fully built at machine level.
`in_possession` is: 12 machines, **1** in the engine. 95 of the 141 unwired states are there.

### The 19 machines with no `engine_code`

| phase | machine | title | states |
|---|---|---|---|
| in_possession | `support-ways` | Support: how does he offer? | 22 |
| in_possession | `ip-team-ways` | Our ball: how are we moving it? | 16 |
| in_possession | `ip-shape` | Our ball: where does he stand? | 14 |
| in_possession | `pass-ways` | Passing: which pass? | 9 |
| in_possession | `carry-ways` | Carrying: how does he take it on? | 8 |
| in_possession | `rest-defence` | Our ball: is he one who stays back? | 7 |
| in_possession | `run-ways` | Running in behind: which run? | 7 |
| in_possession | `receive-ways` | Receiving: how does he take it? | 6 |
| in_possession | `box-ways` | Attacking the box: where and when? | 3 |
| in_possession | `shot-ways` | Shooting: which shot? | 2 |
| in_possession | `cross-ways` | Crossing: which cross? | 1 |
| out_of_possession | `block-ways` | Their ball: how high and how tight? | 12 |
| out_of_possession | `press-triggers` | Their ball: is it time to press? | 7 |
| out_of_possession | `back-line` | Their ball: does the line step, hold or drop? | 5 |
| out_of_possession | `box-defence` | Defending our box: what is his job? | 5 |
| out_of_possession | `intercept-ways` | Intercepting: how does he get it? | 2 |
| set_piece | `set-ours` | Our set piece: what is his part? | 7 |
| set_piece | `set-theirs` | Their set piece: what is his part? | 6 |
| (none) | `ball-read` | Is the ball open or closed? | 2 |
| | **19 machines** | | **141** |

---

## 2. Root cause — machines were never under the sync contract

`game/src/ai/behaviours.list` documents a real three-way contract: a `// [behaviour: <code>]`
tag in the code, a line in the list, a row in `game_engine_behaviours`. It is enforced by
`scripts/check_behaviours.sh` (image build, 1 vs 2) and `scripts/taxonomy/check_engine_sync.py`
(`make game-deploy`, 2 vs 3).

**That contract covers behaviours only.** `check_engine_sync.py` has no mention of machines or
states — grep it. Nothing has ever checked `game_machines` / `game_machine_states` against the
engine, which is exactly why 207 of 302 states quietly carry no `engine_code`.

**Fix the enforcement before fixing the data, or it drifts straight back.**

---

## 3. Structural finding — 191 "states" are not states

| state code shape | wired | unwired |
|---|---|---|
| named (`asleep`, `hiding`, `on_the_lane`) | 86 | 16 |
| concept-ref (`c116`, `c4`, `c250`) | 9 | **191** |

The unwired rows are overwhelmingly **catalogue concepts parked under a machine heading**, not
designed engine states. `support-ways` does not have 22 states — it has 22 concepts about
supporting (*Offer the outlet behind*, *Check in to the ball*, *Find the pocket*, *Lose your
marker*…). A player cannot be in one of 22 mutually exclusive support states.

Consequence for the HUD: a row reads *"machine → the one state he is in now."* That works for
the 86 named states and is meaningless for the 191 concept-refs.

**So `engine_code` cannot be generated mechanically for those 191.** Naming them is sculpting,
not syncing. Scaffold them visible-but-dark; carve after.

Also note machine-level wiring ≠ state-level wiring: `lose-ways` / `win-ways` are wired as
machines but their states are `c0`, `c134`, `c135`… mostly unwired.

---

## 4. The action layer is a second, older system

`game/src/ai/Orders.hpp` — `enum class Why` — 22 actions (Hold, Shoot, Pass, Cross, Dribble,
Clear, KeeperPunt, KeeperPosition, KeeperDive, Press, Chase, MeetPass, Human, TakeRestart,
ThrowIn, CornerKick, LawDistance, AttackBox, InBehind, RunLine, IntoSpace, Mark). From G4.41,
sent in the `BRAIN_LEGEND` frame, explicitly read-only: *"the sim never looks at it."*

**There are zero `game_machines` rows for actions.** Checked by name and title.

Jobs, by contrast, already are a machine: `player-job` → `engine_code = PlayerState`, 17 states,
11 wired, 6 unwired (duel, intercept, cover, recover, screen, sweep).

| layer | engine | DB | gap |
|---|---|---|---|
| machines | 16 `MachineId` | 42 | 26 |
| states | 95 wired | 302 | 207 (191 concept-refs) |
| jobs | `PlayerState` 17 | 17 | 6 unwired |
| **actions** (`Why`) | **22** | **0** | **22 — no rows at all** |
| **techniques** | 0 | **244** | **244 unlinked** |

Caveat: if actions become machines the *sim reads*, `Why`'s "the sim never looks at it"
guarantee ends and goldens can move. Keeping them label-only preserves it.

---

## 5. Screen layout (both surfaces, same grouping)

Actions are not phase-specific — he can pass in any moment. Corners answer *what is he
reading*; the bottom strip answers *what is he doing*, which is the output of whichever
machine won the tick.

```
┌─────────────────────┬────────────────┬─────────────────────┐
│ OUT OF POSSESSION   │     READS      │  IN POSSESSION      │
│ 18 machines         │  whose ball    │  12 machines        │
│                     │  eyes, ball    │                     │
├─────────────────────┤                ├─────────────────────┤
│ TO DEFEND        2  │    [ PITCH ]   │  TO ATTACK       1  │
├─────────────────────┴────────────────┴─────────────────────┤
│   JOB  →  ACTION  →  TECHNIQUE        ← what he's doing     │
└────────────────────────────────────────────────────────────┘
```

Already shipped and reusable (do not rebuild):
- `1f53a6ad` — States panel, bottom left, on by default, picks a player, **dropdown in header**,
  menu Watch list picks him too, every machine in fixed rows. Player selection is already in a
  menu rather than on the pitch.
- `19aafc3f` — monitored player glows on the pitch (3D + 2D).
- `6667b0ea` — ONE source of names: game + learning screens read `game_machines` /
  `game_machine_states` titles via `engine_code`.
- Wire already carries it: `MACHINES: 0x50`, per slot `u8 machine, u8 state, u8 other`,
  decoded at `frontend/js/game/wire.js:383`.

The delta is **grouping into phase corners**, not new plumbing.

---

## 6. Order of work

1. **Extend the contract.** `scripts/taxonomy/check_machine_sync.py` (drafted, see below) holds
   `game_machines` / `game_machine_states` against `Machines.hpp`. Ship it **report-only**
   (`STRICT = False`) — turning it strict now would fail `make game-deploy` for everyone while
   207 states are still unwired. Flip to strict at the end.
2. **Backfill `engine_code`** for the 16 named-but-unwired states and the 19 machines, by
   migration, following the existing `<machine engine_code>.<state code>` convention.
3. **Generate the C++ from the DB** — `gen_machines.py` → `Machines.gen.hpp`, rather than
   hand-typing 141 states. Sync by construction instead of by discipline.
4. **Widen the engine** — `kMachineCount` 16 → 42; the per-player array and the `MACHINES`
   payload grow with it (roughly doubles per slot). New machines land as label-only
   recognitions, Pass 1 pattern, goldens unchanged.
5. **Group both surfaces by phase** — taxonomy State machines tab and the game HUD read the
   same grouped set, 42 rows, unbuilt ones `—`.
6. **Actions** — 22 `Why` values get rows + `engine_code`; decide label-only vs sim-reading
   first (see §4). Techniques (244) hang off actions as a detail column, not as a machine.
7. **Flip `check_machine_sync.py` to `STRICT = True`** and wire into `game-deploy`.

---

## 7. Hazards

- Uncommitted in the tree right now (another live session): `game/src/ai/Brain.cpp` (+33),
  `game/src/ai/behaviours.list` (+2), `frontend/index.html`, plus Calendar/Weather controllers
  and `frontend/js/screens/game-center.js`.
- The two machines the taxonomy page's **"Out of step"** banner names —
  `read_possession_hear_call`, `read_possession_see_turnover` — come from that uncommitted
  Brain.cpp work. Syncing now mints DB rows for code that is neither committed nor deployed.
- `frontend/index.html` holds the cache-buster `?v=` tags any frontend change needs to bump,
  and it already has someone else's uncommitted edits.
- The running game binary is older than the engine source ("built 12 h ago").

## 8. Open decisions for the owner

1. Actions: label-only recognitions (goldens safe) or machines the sim actually reads?
2. The 191 concept-refs: name real states per machine (e.g. support = ~5 states with the 22
   concepts hanging under them), or keep them as a concept list under each machine?
3. Sync the two in-flight `read_possession_*` machines now, or wait for that session to commit?

## 9. Files dropped alongside this plan

- `scripts/taxonomy/check_machine_sync.py` — report-only reconciliation, step 1 above.
  Run: `python3 scripts/taxonomy/check_machine_sync.py`

---

## 10. Corrections from the first live run — READ THIS BEFORE §3 AND §4

`python3 scripts/taxonomy/check_machine_sync.py` on 2026-11-28 reported:

```
engine: 16 MachineId values, 16 state namespaces, 60 state enum values
database: 42 machines, 302 states
machines with no engine_code: 19
states with no engine_code: 207
states whose engine_code breaks <machine>.<state>: 64
```

### 10.1 There is NO single `<machine>.<state>` convention — §6 step 2 is wrong as written

The checker's rule is naive and its "64 broken" count is a **false signal**. At least four
shapes are in use today, all of them deliberate:

| shape | example | machine `engine_code` | state `engine_code` |
|---|---|---|---|
| bare, no prefix | `decisions-on_ball` / `shoot` | `on_ball` | `shoot` |
| bare, no prefix | `decisions-keeper` / `keeper_punt` | `keeper` | `keeper_punt` |
| dotted + renamed leaf | `duel-ways` / `contain-or-step` | `duel` | `duel.contain` |
| underscored | `eyes` / `ball` | `concepts::Eyes` | `eyes_ball` |
| dotted, **real name in engine_code** | `lose-team` / `c16` | `just_lost` | `just_lost.win_it_back` |

So normalising is a **decision to make**, not a backfill to run. Pick one shape first.

### 10.2 Some concept-ref rows are already named — in `engine_code`, not `code`

`lose-team/c16` → `just_lost.win_it_back`, `lose-team/c250` → `just_lost.counter_press`. The DB
`code` is still the catalogue ref `cNNN` while `engine_code` already carries the real state
name. **The naming work in §3 is partly done and hidden in a different column.** Audit
`engine_code` before renaming anything, or that work gets redone.

### 10.3 §4 is wrong: actions ARE already machines, in part

I wrote "zero `game_machines` rows for actions". Not so — the on-ball and keeper action layers
are already machines, wired, with states that map onto `Why`:

- `decisions-on_ball` (`engine_code = on_ball`): shoot, pass, cross, dribble, clear, restart,
  throw_in, corner, in_behind, into_space
- `decisions-keeper` (`engine_code = keeper`): keeper_punt, keeper_pos, keeper_dive

The real action gap is the **off-ball** `Why` values with no machine home: Press, Chase, Mark,
MeetPass, Hold, AttackBox, RunLine, Human, LawDistance. That is roughly **9 to add**, not 22.
§4's table overstates the action gap; everything else in it stands.

### 10.4 Unwired states are not confined to the 19 unwired machines

~66 of the 207 sit inside machines that are already wired: `marking-steps` 12, `engine-cover` 7,
`engine-cover_shadow` 7, `press-arrival` 7, `player-job` 6, `lose-ways` 6, `duel-ways` 4,
`win-ways` 4, `decisions-keeper` 4, `lose-team` 3, `eyes` 2, `engine-double_team` 2,
`engine-loose_ball` 1, `press-approach` 1. Fixing the 19 machines does **not** finish the states.

### 10.5 Checker caveat

`check_machine_sync.py` is report-only (`STRICT = False`) and its convention test encodes the
naive rule above. **Fix the rule to match whatever shape is chosen in 10.1 before trusting that
line.** The two counts that are reliable today are "machines with no engine_code" (19) and
"states with no engine_code" (207).

---

## 11. §10.1 settled (2026-11-28, server session) — ONE engine_code shape

Audit first (§10.2): the 9 `cNNN` rows that carry a real name in `engine_code` are all from
Pass 1 that morning (mig 5045, `lose-team` / `lose-ways` / `win-ways`) — nothing older hidden.

**The shape:** a machine's `engine_code` is an engine machine name (`game_engine_terms` kind
`machine`, e.g. `press_way`); a state's `engine_code` is `<that machine engine_code>.<leaf>` and is
an engine machine-state name (kind `machine_state`, e.g. `press_way.curved`). `<machine>.asleep`
(every machine's state 0) needs no row of its own. Chosen because it is already the majority
(46 rows), it is what the engine registers for every machine since 11/25, and the game + learning
screens already resolve names this way (`machineNames`, via `engine_code`).

Backfill (§6 step 2) therefore = the other layers get engine machine names + machine-state rows and
their DB rows move onto the shape: `on_ball.shoot`, `keeper.dive`, `job.hold_block`,
`phase.in_possession`, `eyes.ball`, `mark_step.contain`. The wire frames keep sending what they send
today (decision / state / phase codes); only the naming rows change.

`check_machine_sync.py` now tests exactly this, both ways (engine MachineId numbers ⇄ engine names ⇄
page rows). First run after the fix: engine ⇄ names in sync (16/16, 0 orphans); 6 machines and 41
states off the shape; 19 machines and 207 states with no engine_code. Still `STRICT = False`.

## 12. Done 2026-11-28 (server session) — all on the table, in sync

- **States sculpted (mig 5047):** every Proposal machine has 2–5 real states; all 191 parked concept cards hang
  under a state (`game_machine_state_concepts`, none dropped — the migration asserts it); each state has a
  "when he enters it" transition (the C++ rule's spec). Action machines: `off_ball` (the engine's off-ball Why)
  and `ball_action` (core::Action — the kick variation). No `cNNN` states remain.
- **C++ from the DB (§6 step 3–4):** `scripts/taxonomy/gen_machines.py` → `game/src/ai/concepts/Machines.gen.hpp`
  (21 machines, wire 17–37, 80 states; numbers kept once given) + the naming rows (mig 5048). Rules in
  `ai/concepts/Recognize.cpp`, run by GameServer after the orders — labels only, not in the hash, not in the
  harness: goldens unchanged, ctest 31/31. 64 states have a rule (⚙️), 16 none yet (✏️, never entered).
- **Enforced (§6 step 7):** `check_machine_sync.py` reads Machines.hpp + Machines.gen.hpp, OK both ways, STRICT,
  in `make game-deploy`. Rename on the page → rerun gen_machines.py or the deploy stops.
- **Surfaces (§5):** page shows the cards under each state; game HUD by phase — what he reads (top, with the
  player list), out of possession + we lose it (left), in possession + we win it + set pieces (right), what he is
  doing (bottom: job, decision, off the ball, kick).
- Brain.cpp / behaviours.list / index.html untouched in this step (the other session's WIP still uncommitted).

## 13. Classes drive the engine — pass 2, first cut (11/28, migs 5080–5089)

Owner: "build it all". What a plan class says now reaches the match, at kickoff, when the club DB has
`physics.plan.drive = 1` (the harness's scratch DB has no row, so its goldens never move).

- **Classes** (🧱 Classes tab, game_classes): `pitch` (static lines, all measured from THEIR goal — theirBox 16.5 m,
  halfwayLine = length / 2 …), `plan` (team-wide: shape, lineOfEngagement → a Pitch line, defensiveLine, freeMen),
  `slot` (one class per numbered position: root plans all 11, a child plan only where it changes the job, extending the
  nearest up its chain — Klopp_433_9 extends Generic_433_9), slot **variants** (Klopp_false_9 / Klopp_running_9: the
  team sheet's pick, game_demo_players.slot_class_id, else the role the man rates best in), `role`, `player`.
- Any variable can be set **against** one formation (game_class_vars.against). directOpponent is computed for every root
  slot × every formation (same lane, facing line — game_refresh_direct_opponents) and a coach's value wins.
- **game_team_plan(team, against)** is the one read: per starter his position class, spot, his man's number; the team's
  line of engagement and line shift. The engine (GameServer::applyPlans) and the HUD (/api/game/plan) both read it.
- **What it drives** (behaviours.list + game_engine_behaviours): `block_plan_defensive_line` (the block that much higher /
  deeper than its formation's generic plan), `press_plan_line_of_engagement` (no presser while their man on the ball is
  nearer his own goal than the line), `do_plan_matchup` (a coach's directOpponent beats the shared numbers for that man);
  plus the spot override on the formation base.
- **Not yet**: realism measured with plans on (fh-game-match against the club DB); methods (pressTrigger, angle, runs)
  driving behaviour; generic slots' roles beyond the wingers / 9; the 🎯 Tactics plans (tactic_plans) feeding classes.

## 14. Ratings feed the engine (11/28, mig 5093)

Owner: "we definitely need ratings to feed game … standard and no clear fav but built in right from beginning" · "the
stats from 2015/16 have baked in that teams and players are diff ratings".
- ONE attribute vocabulary: game_attributes (the roster editor's registry); player classes use its codes.
- game_team_ratings(team): every man × every attribute from his player class chain; unrated = **70 = the 2015/16
  league-average player the engine is fitted to**.
- game_rating_effects (attribute → engine number, per point off 70) is what GameServer::applyRatings reads at kickoff
  (and on a roster reload): each man's PlayerSkill / top speed = league numbers + per_point × (rating − 70).
- Every per_point is **0**: nobody is favoured, goldens stay. Fitting a spread = matching the real between-player and
  between-team spread of 2015/16 while the league averages stay where they are. status 'wired' = has an effect row.
