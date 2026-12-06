-- 5417 (2026-12-06) — U16 and older belong to the Men's / Women's Club.
--
-- Owner 12/06: "all u15, u16, u17, u18 u19 etc age players need to be on
-- liga 1" · "so they see schedule for men" · "and they should show in mens
-- club actually" · "so that they can be put on temple teams etc" · then
-- "u15 can stay with youth actually".  So: U16+ (fh_youth_us_age ≥ 16, the
-- US Club Soccer Aug 1 chart).  They already train at the adult sessions
-- (mig 5102); now the boards say so too.
--
-- LeagueApps still has them in the Boys / Girls Club membership and stays
-- read-only (normalize on FH, not sources), so the correction is the FH row
-- that already exists for this: person_adult_overrides (mig 1047 — off the
-- Boys/Girls board, never placed on a youth team).  What was one hand-made
-- row (Sheldon Rhoden) becomes a rule:
--
--   fh_older_youth_to_adults(min_age DEFAULT 16) — every live Boys/Girls
--   Club member of that age or older gets the override row, a place on the
--   adult home team of their side (fh_adult_place: Liga 1 for boys, Women's
--   for girls — unless already on a team there), and comes off their youth
--   groups.  Safe to run again; it runs on every new youth membership, so
--   the Aug 1 age roll-over is picked up by the first sign-up after it.
--
-- Today: Howard Sherman III and Mark Vasyliev go U16 → Liga 1; Asif Nifaz
-- (already on the men's teams) comes off U16.  From Liga 1 the ⋯ sheet's
-- ⚽ Teams pills put them on Temple / U23 / Super Cup teams.

CREATE OR REPLACE FUNCTION fh_older_youth_to_adults(p_min_age INTEGER DEFAULT 16)
RETURNS INTEGER LANGUAGE plpgsql AS $$
DECLARE r RECORD; n INTEGER := 0;
BEGIN
    FOR r IN
        SELECT DISTINCT ON (p.id) p.id AS person_id, lp.category,
               fh_youth_us_age(p.birth_date) AS age
          FROM person_la_memberships m
          JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
                                     AND lp.variant = 'active' AND lp.category IN ('boys', 'girls')
          JOIN persons p ON p.id = m.person_id
         WHERE m.ended_at IS NULL AND p.birth_date IS NOT NULL
           AND fh_youth_us_age(p.birth_date) >= p_min_age
         ORDER BY p.id, lp.category
    LOOP
        INSERT INTO person_adult_overrides (person_id, note)
        VALUES (r.person_id, 'U' || r.age || ' — U' || p_min_age || '+ is on the adult club (mig 5417, owner 2026-12-06)')
        ON CONFLICT (person_id) DO NOTHING;
        IF FOUND THEN n := n + 1; END IF;

        PERFORM fh_adult_place(r.person_id, CASE r.category WHEN 'boys' THEN 'men' ELSE 'women' END);

        UPDATE team_persons tp
           SET removed_at = now(), removed_reason = 'U' || p_min_age || '+ moved to the adult club (mig 5417)'
          FROM teams t
         WHERE t.id = tp.team_id AND t.gender_category IN ('boys', 'girls')
           AND tp.person_id = r.person_id AND tp.removed_at IS NULL;
    END LOOP;
    RETURN n;
END $$;

CREATE OR REPLACE FUNCTION fn_youth_place_on_membership() RETURNS trigger
LANGUAGE plpgsql AS $$
BEGIN
    IF NEW.ended_at IS NULL
       AND EXISTS (SELECT 1 FROM leagueapps_programs lp
                    WHERE lp.program_id = NEW.la_program_id
                      AND lp.variant = 'active' AND lp.category IN ('boys', 'girls')) THEN
        PERFORM fh_older_youth_to_adults();      -- U16+ → adult club (mig 5417)
        IF NOT EXISTS (SELECT 1 FROM person_adult_overrides o WHERE o.person_id = NEW.person_id) THEN
            PERFORM fh_youth_place(NEW.person_id);
        END IF;
    END IF;
    RETURN NULL;
END $$;

SELECT fh_older_youth_to_adults();
