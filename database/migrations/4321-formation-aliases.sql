-- 4321 (2026-11-28) — formation aliases: one board, several names.
--
-- Owner: "i feel like the 343(41) is really a 361 or really a 541 … same
-- thing really … you can allow for all so we can give a diff name to it"
-- → "aliases, 5-4-1 first".  The 3-4-3 (4-1) board (mig 1119) is the same
-- eleven as the 5-4-1: three centre-backs, two wing-backs, a flat four, one
-- striker — the wing-backs' height is the only difference (dropped = 5-4-1,
-- level with the four = 3-6-1, pushed on = 3-4-3).
--
-- formation_aliases holds every name a board goes by, in the order the
-- picker shows them (joined " · ").  A board with no rows shows its code.
-- formations.code stays the key (FIELD_SIZES in game-center.js, FKs).

CREATE TABLE IF NOT EXISTS formation_aliases (
    id           serial PRIMARY KEY,
    formation_id integer NOT NULL REFERENCES formations(id) ON DELETE CASCADE,
    name         text NOT NULL,
    sort_order   integer NOT NULL DEFAULT 0,
    UNIQUE (formation_id, name)
);

INSERT INTO formation_aliases (formation_id, name, sort_order)
SELECT f.id, v.name, v.o
  FROM formations f,
       (VALUES ('5-4-1', 1), ('3-6-1', 2), ('3-4-3 (4-1)', 3)) AS v(name, o)
 WHERE f.code = '3-4-3 (4-1)'
ON CONFLICT (formation_id, name) DO NOTHING;

-- Its family is the 5-4-1 (mig 1938 filed it under 3-4-3).
UPDATE formations f SET family_id = g.id
  FROM game_formation_families g
 WHERE f.code = '3-4-3 (4-1)' AND g.code = '5-4-1';
