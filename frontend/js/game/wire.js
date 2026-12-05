// frontend/js/game/wire.js
//
// fh-game.v2 binary codec, browser side (game/PROTOCOL.md is the contract;
// this mirrors the layouts locked in G0.3). Little-endian throughout.
//
// Fixed64 (Q32.32) raw values cross the wire as i64. The sim's determinism
// lives server-side only, so the client may convert to JS floats freely —
// rendering is cosmetic dressing over authoritative state (DESIGN.md §2).

(function () {
  'use strict';

  const FX = 4294967296; // 2^32

  const FrameType = {
    HELLO: 0x01,
    GOODBYE: 0x02,
    PLAYER_INTENT: 0x10,
    SNAPSHOT: 0x20,
    EVENT: 0x21,
    CLAIM: 0x30,
    SPEED: 0x31,          // admin sets sim speed %; s→c the current speed
    ROSTER: 0x34,
    TEAMS: 0x38,
    RELOAD_ROSTERS: 0x39,
    BRAIN: 0x3B,          // each player's decision, ~5 Hz to watchers
    BRAIN_WATCH: 0x3C,
    BRAIN_LEGEND: 0x3D,
    TEAM_LIST: 0x45,      // 2.1 s→c: every team a match can be made of (a names list)
    NEW_MATCH: 0x46,      // 2.1 c→s admin: a TEAMS payload, names only — kick off that match
    CONCEPT_LEGEND: 0x47, // 2.2 s→c: the trainer's labels — game_concepts id, name, title (mig 1199)
    STEP: 0x48,           // 2.2 c→s admin: play to the next pass, then pause (trainer step 3)
    MIND: 0x49,           // 2.4 s→c: one watched player's mind — states, eyes, memory, options (UTF-8 JSON; teaching rooms)
    PAIRS: 0x4B,          // 2.5 s→c: direct opponents — u8 count, per slot u8: his man in the low 6 bits, how in the top 2 (1 matchup, 2 battle, 3 nearest), 255 none; with BRAIN
    REACH: 0x4C,          // 2.6 s→c: pressing distance — u8 count, per slot u16 reach dm (0xFFFF none), u8 flags (1 in, 2 man on ball), u8 help; with PAIRS
    SHADOW: 0x4D,         // 2.7 s→c: cover shadows — u8 count, u8 body half-width dm, u8 u8 the receiver each side's presser should hide, per slot u32 mask of opponents he hides; with PAIRS
    PHASE: 0x4E,          // 2.8 s→c: each team's phase — u8 home, u8 away (0 in possession … 5 their set piece); with PAIRS
    STATES: 0x4F,         // 2.9 s→c: each man's state — u8 count, per slot u8 len + game_engine_terms code (or the engine's name); with PAIRS
    MACHINES: 0x50,       // 2.10 s→c: the concept machines awake — u8 count, per slot u8 n then n × (u8 machine, u8 state, u8 other | 255); with PAIRS
    DISCIPLINE: 0x53,     // 2.15 s→c (Law 12.4, mig 5384): u8 count, per slot u8 0 clean / 1 cautioned / 2 sent off
    INTERVAL: 0x52,       // 2.13 both (Law 7.2): s→c u16 seconds of the half-time interval left (0 = over); c→s empty = ready
    POSS_READ: 0x51,      // 2.12 s→c: who has the ball as each man reads it — u8 count, per slot u8 his own phase | 0x80 the ball turned, he has not read it yet; with PAIRS
    MIND_WATCH: 0x4A,     // 2.4 c→s: u8 slot — watch that player's mind (255 = stop)
    // 2.0 (G5.23) retired with the old brain: 0x32 0x33 0x35-0x37 0x3A 0x3E-0x44.
  };

  const utf8 = new TextDecoder();



  // i64 raw (Q32.32) → JS float. BigInt keeps 64-bit exactness before the
  // one deliberate float conversion at the boundary.
  function fx(view, at) {
    return Number(view.getBigInt64(at, true)) / FX;
  }

  function decodeFrame(buf) {
    // One WebSocket message = one or more envelope frames.
    const view = new DataView(buf);
    const frames = [];
    let at = 0;
    while (at + 4 <= buf.byteLength) {
      const len = view.getUint16(at, true);
      const type = view.getUint8(at + 2);
      if (at + 4 + len > buf.byteLength) break; // truncated tail: stop
      frames.push({ type, payloadAt: at + 4, payloadLen: len });
      at += 4 + len;
    }
    return frames;
  }

  // Law 1's markings (metres): the engine sends its own on HELLO 2.4 (core::Pitch, game_law_measures, mig 5370);
  // these are the Law's numbers, for an older server or a page drawn with no match.
  const LAW1 = { goalHalfWidth: 3.66, goalHeight: 2.44, goalAreaDepth: 5.5, penaltyAreaDepth: 16.5,
                 penaltyMark: 11, penaltyArcRadius: 9.15, centreCircleRadius: 9.15, cornerArcRadius: 1, postWidth: 0.12 };
  function law1Of(hello) { return Object.assign({}, LAW1, hello && hello.law1); }   // an older server: the Law's own for what it leaves out
  // Law 2's ball (m): the engine sends its own on HELLO 2.5 (core::MatchBall, mig 5374); the Goff & Carré ball otherwise.
  const LAW2 = { ballDiameter: 0.218 };
  function law2Of(hello) { return (hello && hello.law2) || LAW2; }

  function decodeHello(view, at, len) {
    const law1 = len >= 94 ? {
      goalHalfWidth: fx(view, at + 30), goalHeight: fx(view, at + 38), goalAreaDepth: fx(view, at + 46),
      penaltyAreaDepth: fx(view, at + 54), penaltyMark: fx(view, at + 62), penaltyArcRadius: fx(view, at + 70),
      centreCircleRadius: fx(view, at + 78), cornerArcRadius: fx(view, at + 86),
    } : LAW1;
    const law2 = len >= 102 ? { ballDiameter: fx(view, at + 94) } : LAW2;
    if (len >= 110) law1.postWidth = fx(view, at + 102);   // 2.14 (mig 5382): Law 1's goal frame
    return {
      law1, law2,
      major: view.getUint8(at),
      minor: view.getUint8(at + 1),
      patch: view.getUint8(at + 2),
      matchId: Number(view.getBigUint64(at + 3, true)),
      tickRate: view.getUint8(at + 11),
      capabilities: view.getUint8(at + 12),
      slotCount: view.getUint8(at + 13),
      pitchHalfX: fx(view, at + 14),
      pitchHalfY: fx(view, at + 22),
    };
  }

  function decodeSnapshot(view, at) {
    const tick = Number(view.getBigUint64(at, true));
    const count = view.getUint8(at + 8);
    const players = new Array(count);
    let p = at + 9;
    for (let i = 0; i < count; i++) {
      players[i] = {
        x: fx(view, p),
        y: fx(view, p + 8),
        vx: fx(view, p + 16),
        vy: fx(view, p + 24),
        flags: view.getUint8(p + 32),
      };
      p += 33;
    }
    // Ball record (protocol 1.1 additive tail).
    const ball = { x: fx(view, p), y: fx(view, p + 8), z: fx(view, p + 16),
                   owner: view.getUint8(p + 24) };
    p += 25;
    // Match structure (1.2 tail): score, period, clock seconds, restart.
    const match = { score0: view.getUint8(p), score1: view.getUint8(p + 1),
                    period: view.getUint8(p + 2),
                    clockSec: view.getUint16(p + 3, true),
                    restartTeam: view.getUint8(p + 5) };
    p += 6;
    // Facing (1.8 tail, G4.53): i8 x | i8 y per player, unit ×127 — the
    // body's facing apart from its velocity (a backpedal faces against it).
    if (p + 2 * count <= view.byteLength) {
      for (let i = 0; i < count; i++) {
        players[i].fx = view.getInt8(p + 2 * i) / 127;
        players[i].fy = view.getInt8(p + 2 * i + 1) / 127;
      }
      p += 2 * count;
    }
    // Officials (1.16 tail, G4.93): u8 count, then per official i64 x |
    // i64 y | i8 face x | i8 face y | u8 flags (bit0 = flag up) — the
    // referee (0) and the assistants (1 on +y, 2 on -y). Not player slots.
    let officials = null;
    if (p + 1 <= view.byteLength) {
      const n = view.getUint8(p); p += 1;
      if (p + 19 * n <= view.byteLength) {
        officials = new Array(n);
        for (let i = 0; i < n; i++) {
          officials[i] = { x: fx(view, p), y: fx(view, p + 8),
                           fx: view.getInt8(p + 16) / 127, fy: view.getInt8(p + 17) / 127,
                           flags: view.getUint8(p + 18) };
          p += 19;
        }
      }
    }
    // Feet (2.3 tail, G5.77): per player u8 down bits | i16 x0 | i16 y0 | i16 x1 | i16 y1 (cm) |
    // u8 prog0 | u8 prog1 — where each foot stands (in the air: where it will land) and how far
    // through its stance / swing. The engine's own steps: the viewer plants them exactly.
    if (p + 11 * count <= view.byteLength) {
      for (let i = 0; i < count; i++) {
        const d = view.getUint8(p);
        players[i].feet = [
          { down: !!(d & 1), x: view.getInt16(p + 1, true) / 100, y: view.getInt16(p + 3, true) / 100, prog: view.getUint8(p + 9) / 255 },
          { down: !!(d & 2), x: view.getInt16(p + 5, true) / 100, y: view.getInt16(p + 7, true) / 100, prog: view.getUint8(p + 10) / 255 },
        ];
        p += 11;
      }
    }
    return { tick, players, ball, match, officials };
  }

  function decodeRoster(view, at, payloadLen) {
    // 2.0: per slot a name; then each slot's position number (9 = the striker).
    const n = view.getUint8(at);
    let p = at + 1;
    const slots = [];
    for (let i = 0; i < n; i++) {
      const len = view.getUint8(p); p += 1;
      const name = utf8.decode(new Uint8Array(view.buffer, view.byteOffset + p, len));
      p += len;
      slots.push({ name });
    }
    if (payloadLen != null && p < at + payloadLen) {
      const c = view.getUint8(p); p += 1;
      for (let i = 0; i < c && i < slots.length; i++) slots[i].number = view.getUint8(p + i) || null;
      p += c;
    }
    // 2.11 tail: each side's formation code, then per slot its board label (RB …) and role (full-back …).
    if (payloadLen != null && p < at + payloadLen) {
      const str = () => { const len = view.getUint8(p); p += 1; const t = utf8.decode(new Uint8Array(view.buffer, view.byteOffset + p, len)); p += len; return t; };
      slots.formation = [str(), str()];
      const c = view.getUint8(p); p += 1;
      for (let i = 0; i < c; i++) { const label = str(), role = str(); if (slots[i]) { slots[i].label = label; slots[i].role = role; } }
    }
    return slots;
  }

  // 1.5: the two teams playing (game_demo_teams names), UTF-8.
  function decodeTeams(view, at, payloadLen) {
    let p = at;
    const out = [];
    for (let t = 0; t < 2; t++) {
      const len = view.getUint8(p); p += 1;
      out.push(utf8.decode(new Uint8Array(view.buffer, view.byteOffset + p, len)));
      p += len;
    }
    // G4.31: optional trailing kits — per team shirt/shorts/socks/trim,
    // each u8 present + r g b.
    const kits = [null, null];
    if (payloadLen != null && p + 32 <= at + payloadLen) {
      for (let t = 0; t < 2; t++) {
        const k = {};
        for (const part of ['shirt', 'shorts', 'socks', 'trim']) {
          const on = view.getUint8(p);
          const rgb = (view.getUint8(p + 1) << 16) | (view.getUint8(p + 2) << 8) | view.getUint8(p + 3);
          p += 4;
          if (on) k[part] = rgb;
        }
        kits[t] = k;
      }
    }
    // 2.6 (mig 5377, Law 4.3): each keeper's kit, then the officials' kit — same parts, chosen by the server
    // to stand apart from both sides' shirts. null = none sent (older server or none listed).
    const keeperKits = [null, null];
    let officialKit = null;
    const part4 = () => {
      const k = {};
      let any = false;
      for (const part of ['shirt', 'shorts', 'socks', 'trim']) {
        const on = view.getUint8(p);
        const rgb = (view.getUint8(p + 1) << 16) | (view.getUint8(p + 2) << 8) | view.getUint8(p + 3);
        p += 4;
        if (on) { k[part] = rgb; any = true; }
      }
      return any ? k : null;
    };
    if (payloadLen != null && p + 48 <= at + payloadLen) {
      keeperKits[0] = part4(); keeperKits[1] = part4(); officialKit = part4();
    }
    return { home: out[0], away: out[1], kits, keeperKits, officialKit };
  }

  // 1.5 admin: re-read both teams from the club DB (lineups, attributes…).
  function encodeReloadRosters() {
    return envelope(FrameType.RELOAD_ROSTERS, new ArrayBuffer(0));
  }

  // 2.1 (G5.35) admin: kick off a new match between any two teams.
  function encodeNewMatch(home, away) {
    const enc = new TextEncoder();
    const h = enc.encode(home).slice(0, 60), a = enc.encode(away).slice(0, 60);
    const p = new Uint8Array(2 + h.length + a.length);
    p[0] = h.length; p.set(h, 1);
    p[1 + h.length] = a.length; p.set(a, 2 + h.length);
    return envelope(FrameType.NEW_MATCH, p.buffer);
  }

  function decodeNames(view, at) {
    // A list of names (BRAIN_LEGEND: the decision names, index = why code).
    const n = view.getUint8(at);
    let p = at + 1;
    const names = [];
    for (let i = 0; i < n; i++) {
      const len = view.getUint8(p); p += 1;
      const name = utf8.decode(new Uint8Array(view.buffer, view.byteOffset + p, len));
      p += len;
      names.push(name);
    }
    return names;
  }

  // u8 count, per slot u8 why | i16 target x dm | i16 target y dm | u8 other (255 none)
  // | u8 concept (2.2: the game_concepts id he's playing out of possession, 255 none).
  function decodeBrain(view, at) {
    const n = view.getUint8(at);
    const out = [];
    let p = at + 1;
    for (let i = 0; i < n; i++) {
      out.push({ why: view.getUint8(p), tx: view.getInt16(p + 1, true) / 10,
                 ty: view.getInt16(p + 3, true) / 10, other: view.getUint8(p + 5),
                 concept: view.getUint8(p + 6) });
      p += 7;
    }
    return out;
  }

  // 2.2 CONCEPT_LEGEND: u8 count, per entry u8 id | u8 len name | u8 len title.
  // Returns { id: { name, title } } — the wording is game_concepts' (the board's).
  function decodeConceptLegend(view, at) {
    const n = view.getUint8(at);
    let p = at + 1;
    const out = {};
    const str = () => {
      const len = view.getUint8(p); p += 1;
      const t = utf8.decode(new Uint8Array(view.buffer, view.byteOffset + p, len));
      p += len;
      return t;
    };
    for (let i = 0; i < n; i++) {
      const id = view.getUint8(p); p += 1;
      const name = str();
      out[id] = { name, title: str() };
    }
    return out;
  }

  function encodeBrainWatch(on) {
    const p = new ArrayBuffer(1);
    new DataView(p).setUint8(0, on ? 1 : 0);
    return envelope(FrameType.BRAIN_WATCH, p);
  }

  // 1.10 (G4.61): sim speed in % of real time — 100 live, 5 slow motion,
  // 400 fast forward, 0 paused. Same ticks either way.
  function encodeSpeed(pct) {
    const p = new ArrayBuffer(2);
    new DataView(p).setUint16(0, pct, true);
    return envelope(FrameType.SPEED, p);
  }
  // 2.2 STEP: u16 pct — the speed to play the pass at (0 = 1×).
  function encodeStep(pct) {
    const p = new ArrayBuffer(2);
    new DataView(p).setUint16(0, pct || 100, true);
    return envelope(FrameType.STEP, p);
  }
  // 2.5 PAIRS: who each man's direct opponent is (game/src/ai/concepts/DirectOpponent) → [slot | 255].
  // → [slot | 255], with .how[slot] = 'matchup' | 'battle' | 'nearest' | null.
  function decodePairs(view, at) {
    const n = view.getUint8(at), out = new Array(n), how = new Array(n);
    for (let i = 0; i < n; i++) {
      const v = view.getUint8(at + 1 + i);
      out[i] = v === 255 ? 255 : v & 63;
      how[i] = v === 255 ? null : [null, 'matchup', 'battle', 'nearest'][v >> 6];
    }
    out.how = how;
    return out;
  }
  // 2.6 REACH: can he get to his man while a pass to him travels (game/src/ai/concepts/PressingDistance)
  // → [{ reach (m) | null, in, onBall, help }].
  function decodeReach(view, at) {
    const n = view.getUint8(at), out = new Array(n);
    for (let i = 0; i < n; i++) {
      const o = at + 1 + i * 4, v = view.getUint16(o, true), f = view.getUint8(o + 2);
      out[i] = { reach: v === 0xFFFF ? null : v / 10, in: !!(f & 1), onBall: !!(f & 2), goalSide: !!(f & 4), help: view.getUint8(o + 3) };
    }
    return out;
  }
  // 2.7 SHADOW: who each man hides from the ball (game/src/ai/concepts/CoverShadow)
  // → { body (m), screen: [slot | 255, slot | 255], hidden: [u32 mask per slot] }.
  function decodeShadow(view, at) {
    const n = view.getUint8(at), hidden = new Array(n);
    for (let i = 0; i < n; i++) hidden[i] = view.getUint32(at + 4 + i * 4, true);
    return { body: view.getUint8(at + 1) / 10, screen: [view.getUint8(at + 2), view.getUint8(at + 3)], hidden };
  }
  // 2.4 MIND_WATCH: u8 slot (255 = stop).
  function encodeMindWatch(slot) {
    const p = new ArrayBuffer(1);
    new DataView(p).setUint8(0, slot == null ? 255 : slot);
    return envelope(FrameType.MIND_WATCH, p);
  }
  // 2.4 MIND: the payload is UTF-8 JSON (game/src/teach/TeachingServer::mindJson).
  function decodeMind(view, at, len) {
    try { return JSON.parse(utf8.decode(new Uint8Array(view.buffer, view.byteOffset + at, len))); } catch (e) { return null; }
  }
  // 2.13 INTERVAL (Law 7.2): ready for the second half — empty payload.
  function encodeIntervalReady() { return envelope(FrameType.INTERVAL, new ArrayBuffer(0)); }
  function decodeInterval(view, at) { return view.getUint16(at, true); }
  // 2.15 DISCIPLINE (Law 12.4): each slot's record this match.
  function decodeDiscipline(view, at) {
    const n = view.getUint8(at), out = [];
    for (let i = 0; i < n; i++) out.push(view.getUint8(at + 1 + i));
    return out;
  }
  function decodeSpeed(view, at) {
    return view.getUint16(at, true);
  }

  function decodeEvent(view, at) {
    return {
      eventType: view.getUint8(at),
      team: view.getUint8(at + 1),
      tick: Number(view.getBigUint64(at + 2, true)),
    };
  }

  // ── encoders (client → server) ────────────────────────────────────────

  function envelope(type, payload) {
    const buf = new ArrayBuffer(4 + payload.byteLength);
    const view = new DataView(buf);
    view.setUint16(0, payload.byteLength, true);
    view.setUint8(2, type);
    view.setUint8(3, 0);
    new Uint8Array(buf, 4).set(new Uint8Array(payload));
    return buf;
  }

  function encodeClaim(slot, claim) {
    const p = new ArrayBuffer(2);
    const v = new DataView(p);
    v.setUint8(0, slot);
    v.setUint8(1, claim ? 1 : 0);
    return envelope(FrameType.CLAIM, p);
  }

  // action: 0 none, 1 ground kick, 2 lofted kick (PROTOCOL.md §4).
  function encodeIntent(slot, moveX, moveY, action) {
    const p = new ArrayBuffer(18);
    const v = new DataView(p);
    v.setUint8(0, slot);
    v.setBigInt64(1, BigInt(Math.round(moveX * FX)), true);
    v.setBigInt64(9, BigInt(Math.round(moveY * FX)), true);
    v.setUint8(17, action || 0);
    return envelope(FrameType.PLAYER_INTENT, p);
  }

  // Law 8.1 (mig 5381): which way a side attacks — +1 toward +x. Home attacks +x in the first half; the teams change
  // ends at half-time (the server's World::changeEnds), so in the second half (snapshot period 2) it is the other way.
  function attackSign(team, period) {
    const s = team === 0 ? 1 : -1;
    return period === 2 ? -s : s;
  }

  window.GameWire = {
    FrameType,
    attackSign,
    encodeReloadRosters,
    encodeNewMatch,
    decodeTeams,
    encodeSpeed,
    decodeSpeed,
    encodeIntervalReady,
    decodeInterval,
    decodeDiscipline,
    decodeRoster,
    decodeNames,
    decodeConceptLegend,
    encodeStep,
    encodeMindWatch,
    decodePairs,
    decodeReach,
    decodeShadow,
    decodeMachines: (view, at) => {   // → per slot [{ machine, state, other | 255 }]
      const n = view.getUint8(at), out = new Array(n);
      let o = at + 1;
      for (let i = 0; i < n; i++) {
        const k = view.getUint8(o); o++;
        out[i] = [];
        for (let j = 0; j < k; j++) { out[i].push({ machine: view.getUint8(o), state: view.getUint8(o + 1), other: view.getUint8(o + 2) }); o += 3; }
      }
      return out;
    },
    decodePossRead: (view, at) => {   // → per slot { phase (ai::Phase index), turning }
      const n = view.getUint8(at), out = new Array(n);
      for (let i = 0; i < n; i++) { const b = view.getUint8(at + 1 + i); out[i] = { phase: b & 0x7f, turning: (b & 0x80) !== 0 }; }
      return out;
    },
    decodeStates: (view, at) => {
      const n = view.getUint8(at), out = new Array(n);
      let o = at + 1;
      for (let i = 0; i < n; i++) { const len = view.getUint8(o); out[i] = new TextDecoder().decode(new Uint8Array(view.buffer, view.byteOffset + o + 1, len)); o += 1 + len; }
      return out;
    },
    decodePhase: (view, at) => [view.getUint8(at), view.getUint8(at + 1)],
    decodeMind,
    decodeBrain,
    encodeBrainWatch,
    decodeFrame,
    decodeHello,
    law1Of,
    law2Of,
    decodeSnapshot,
    decodeEvent,
    encodeClaim,
    encodeIntent,
  };
})();
