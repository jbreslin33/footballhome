-- 5075 (2026-11-28): what each player KNOWS of every concept card, and from it his UNDERSTANDING of his place in a plan (owner
-- 11/28: "how do we handle again the understanding of their place in klopp 433 or generic one etc" · "yes build it").
-- game_demo_player_knows: every player × every behaviour card, 0-100, with its source —
--   curated      his own (named) class sets 'knows:<card>'
--   experienced  a card his own team's plan uses for his slot (trained every week): at least 75
--   derived      anything else: his classes' value if they have one, else his proficiency in the roles that use the card
--                (× 0.9), else his general understanding ((reading + best known role) / 2 × 0.6)
-- His understanding of a slot in ANY plan is then computed (game_slot_understanding): the cards that slot's methods use,
-- resolved up the plan's class chain, averaged over his knowledge, × familiarity (his own plan 1.0, one it extends 0.95,
-- any other 0.8).
BEGIN;
CREATE TABLE game_demo_player_knows (
  team_id integer NOT NULL, shirt integer NOT NULL, concept_id smallint NOT NULL REFERENCES game_concepts(id),
  pct smallint NOT NULL CHECK (pct BETWEEN 0 AND 100), source text NOT NULL CHECK (source IN ('curated', 'experienced', 'derived')),
  PRIMARY KEY (team_id, shirt, concept_id));

-- the cards a plan slot uses: its methods resolved up the plan chain, the most specific class and position winning
CREATE OR REPLACE FUNCTION game_plan_slot_cards(p_plan integer, p_pos text, p_slot integer)
RETURNS TABLE (method text, concept_id smallint) LANGUAGE sql STABLE AS $$
  WITH RECURSIVE ch AS (SELECT id, parent_id, 0 AS depth FROM game_classes WHERE id = p_plan
                        UNION ALL SELECT c.id, c.parent_id, ch.depth + 1 FROM ch JOIN game_classes c ON c.id = ch.parent_id)
  SELECT DISTINCT ON (m.method) m.method, m.concept_id
    FROM ch JOIN game_class_methods m ON m.class_id = ch.id
   WHERE m.position IN ('', p_pos, p_pos || '#' || p_slot)
   ORDER BY m.method, ch.depth, CASE m.position WHEN p_pos || '#' || p_slot THEN 0 WHEN p_pos THEN 1 ELSE 2 END
$$;

CREATE OR REPLACE FUNCTION game_refresh_player_knows() RETURNS void LANGUAGE sql AS $$
  DELETE FROM game_demo_player_knows;
  WITH RECURSIVE pc AS (
      SELECT p.team_id, p.shirt, p.player_class_id AS cid, 0 AS depth FROM game_demo_players p WHERE p.player_class_id IS NOT NULL
      UNION ALL SELECT pc.team_id, pc.shirt, c.parent_id, pc.depth + 1 FROM pc JOIN game_classes c ON c.id = pc.cid WHERE c.parent_id IS NOT NULL),
    named AS (SELECT player_class_id AS cid FROM game_demo_players WHERE player_class_id IS NOT NULL GROUP BY 1 HAVING count(*) = 1),
    cls_knows AS (
      SELECT DISTINCT ON (pc.team_id, pc.shirt, v.var) pc.team_id, pc.shirt, substr(v.var, 7)::smallint AS cid,
             (v.value #>> '{}')::numeric AS val, (pc.depth = 0 AND pc.cid IN (SELECT cid FROM named)) AS curated
        FROM pc JOIN game_class_vars v ON v.class_id = pc.cid AND v.position = '' AND v.var LIKE 'knows:%'
       ORDER BY pc.team_id, pc.shirt, v.var, pc.depth),
    reading AS (
      SELECT DISTINCT ON (pc.team_id, pc.shirt) pc.team_id, pc.shirt, (v.value #>> '{}')::numeric AS val
        FROM pc JOIN game_class_vars v ON v.class_id = pc.cid AND v.position = '' AND v.var = 'reading'
       ORDER BY pc.team_id, pc.shirt, pc.depth),
    role_est AS (
      SELECT r.team_id, r.shirt, m.concept_id AS cid, avg(r.proficiency) AS val
        FROM game_class_methods m JOIN game_classes rc ON rc.id = m.class_id AND rc.kind = 'role'
        JOIN game_demo_player_roles r ON r.role_class_id = m.class_id
       WHERE m.concept_id IS NOT NULL GROUP BY 1, 2, 3),
    slot_cards AS (
      SELECT p.team_id, p.shirt, sc.concept_id AS cid
        FROM game_demo_players p JOIN game_demo_teams t ON t.id = p.team_id AND t.plan_class_id IS NOT NULL,
             LATERAL game_plan_slot_cards(t.plan_class_id, p.position, p.lineup_slot) sc
       WHERE p.lineup_slot IS NOT NULL AND sc.concept_id IS NOT NULL)
  INSERT INTO game_demo_player_knows (team_id, shirt, concept_id, pct, source)
  SELECT p.team_id, p.shirt, c.id,
         LEAST(100, GREATEST(0, round(CASE
           WHEN ck.curated THEN ck.val
           WHEN sc.cid IS NOT NULL THEN GREATEST(75, COALESCE(ck.val, re.val, gen.val, 30))
           ELSE COALESCE(ck.val, re.val * 0.9, gen.val, 20) END)))::smallint,
         CASE WHEN ck.curated THEN 'curated' WHEN sc.cid IS NOT NULL THEN 'experienced' ELSE 'derived' END
    FROM game_demo_players p CROSS JOIN game_concepts c
    LEFT JOIN cls_knows ck ON ck.team_id = p.team_id AND ck.shirt = p.shirt AND ck.cid = c.id
    LEFT JOIN role_est re ON re.team_id = p.team_id AND re.shirt = p.shirt AND re.cid = c.id
    LEFT JOIN reading rd ON rd.team_id = p.team_id AND rd.shirt = p.shirt
    -- his general football understanding, for a card nothing else speaks to: (reading + his best known role) / 2 × 0.6
    LEFT JOIN LATERAL (SELECT (rd.val + max(r.proficiency)) / 2 * 0.6 AS val FROM game_demo_player_roles r
                        WHERE r.team_id = p.team_id AND r.shirt = p.shirt AND r.source <> 'derived') gen ON true
    LEFT JOIN (SELECT DISTINCT team_id, shirt, cid FROM slot_cards) sc ON sc.team_id = p.team_id AND sc.shirt = p.shirt AND sc.cid = c.id
   WHERE c.kind = 'behaviour' AND p.player_class_id IS NOT NULL;
$$;

-- his understanding of a slot in any plan: the slot's cards × what he knows × familiarity with that plan
CREATE OR REPLACE FUNCTION game_slot_understanding(p_team integer, p_shirt integer, p_plan integer, p_pos text DEFAULT NULL, p_slot integer DEFAULT NULL)
RETURNS TABLE (understanding integer, cards integer, weakest_card smallint, weakest_pct smallint) LANGUAGE sql STABLE AS $$
  WITH me AS (SELECT p.*, t.plan_class_id AS own FROM game_demo_players p JOIN game_demo_teams t ON t.id = p.team_id
               WHERE p.team_id = p_team AND p.shirt = p_shirt),
       own_chain AS (SELECT id FROM game_classes WHERE id IN (WITH RECURSIVE ch AS (SELECT own AS id FROM me UNION ALL
                       SELECT c.parent_id FROM ch JOIN game_classes c ON c.id = ch.id WHERE c.parent_id IS NOT NULL) SELECT id FROM ch)),
       cards AS (SELECT sc.concept_id FROM me, LATERAL game_plan_slot_cards(p_plan, COALESCE(p_pos, me.position), COALESCE(p_slot, me.lineup_slot)) sc
                  WHERE sc.concept_id IS NOT NULL),
       k AS (SELECT c.concept_id, kn.pct FROM cards c JOIN game_demo_player_knows kn ON kn.team_id = p_team AND kn.shirt = p_shirt AND kn.concept_id = c.concept_id)
  SELECT round(avg(k.pct) * (SELECT CASE WHEN p_plan = me.own THEN 1.0 WHEN p_plan IN (SELECT id FROM own_chain) THEN 0.95 ELSE 0.8 END FROM me))::int,
         count(*)::int,
         (SELECT concept_id FROM k ORDER BY pct, concept_id LIMIT 1), (SELECT pct FROM k ORDER BY pct, concept_id LIMIT 1)
    FROM k
$$;

-- keep both current: attributes / demands / knows (class vars), methods, players' classes, teams' plans
CREATE OR REPLACE FUNCTION game_refresh_player_roles_trg() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN PERFORM game_refresh_player_roles(); PERFORM game_refresh_player_knows(); RETURN NULL; END $$;
CREATE TRIGGER game_class_methods_refresh AFTER INSERT OR UPDATE OR DELETE ON game_class_methods
  FOR EACH STATEMENT EXECUTE FUNCTION game_refresh_player_roles_trg();
CREATE TRIGGER game_demo_teams_plan_refresh AFTER UPDATE OF plan_class_id ON game_demo_teams
  FOR EACH STATEMENT EXECUTE FUNCTION game_refresh_player_roles_trg();
SELECT game_refresh_player_knows();
-- Vardy's Ranieri slot method gets its card, so his own slot can be measured
UPDATE game_class_methods SET concept_id = 180 WHERE method = 'out_of_possession' AND position = 'ST#10'
   AND class_id = (SELECT id FROM game_classes WHERE code = 'ranieri442');
COMMIT;
