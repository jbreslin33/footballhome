-- 5358 — 🧑‍🏫 Coaching lead text: weekday youth slots only.
-- Owner 12/04: "leave out weekend stuff for now. as it is volatile" (the Sunday indoor trials were #10).
-- Same fh_lead_coach_copy() as mig 5357 with ps.isodow <= 5.
BEGIN;

CREATE OR REPLACE FUNCTION fh_lead_coach_copy() RETURNS json
LANGUAGE sql STABLE AS $$
    WITH youth AS (SELECT DISTINCT helps_section_id AS sid FROM volunteer_shifts
                    WHERE is_active AND helps_section_id IS NOT NULL),
    s AS (
        -- age band: "U5–U8" when every team is a U-number, else the team names
        SELECT ps.isodow, ps.starts_at, ps.ends_at,
               (SELECT CASE WHEN bool_and(t.name ~ '^U[0-9]+$')
                            THEN CASE WHEN min(substr(t.name, 2)::int) = max(substr(t.name, 2)::int)
                                      THEN 'U' || min(substr(t.name, 2)::int)
                                      ELSE 'U' || min(substr(t.name, 2)::int) || '–U' || max(substr(t.name, 2)::int) END
                            ELSE string_agg(t.name, ', ' ORDER BY t.name) END
                  FROM teams t WHERE t.id = ANY (ps.team_ids)) AS teams
          FROM fh_practice_sessions() ps
         WHERE ps.isodow <= 5   -- weekdays only: weekend sessions are volatile (owner 12/04)
           AND cardinality(ps.team_ids) > 0
           AND NOT EXISTS (SELECT 1 FROM unnest(ps.team_ids) tid JOIN teams t ON t.id = tid
                            WHERE t.club_section_id NOT IN (SELECT sid FROM youth))
    ),
    n AS (
        SELECT row_number() OVER (ORDER BY isodow, starts_at) AS k,
               to_char(DATE '2024-01-01' + (isodow - 1), 'FMDy') || ' '
               || to_char(starts_at, 'FMHH12:MI')
               || CASE WHEN to_char(starts_at, 'AM') <> to_char(ends_at, 'AM') THEN ' ' || to_char(starts_at, 'AM') ELSE '' END
               || '–' || to_char(ends_at, 'FMHH12:MI AM')
               || ' · ' || teams AS line
          FROM s
    )
    SELECT json_build_object(
        'slots', (SELECT string_agg(k || '. ' || line, E'\n' ORDER BY k) FROM n),
        'volunteer_steps', (SELECT string_agg('• ' || label, E'\n' ORDER BY sort_order, code)
                              FROM onboarding_steps WHERE stage = 'volunteer' AND is_active),
        'paid_steps', (SELECT string_agg('• ' || label, E'\n' ORDER BY sort_order, code) FROM onboarding_steps WHERE stage = 'paid' AND is_active));
$$;

COMMIT;
