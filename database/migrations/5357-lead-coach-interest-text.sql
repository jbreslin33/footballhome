-- 5357 — 🧑‍🏫 Coaching: the standard text for a lead who wants to coach.
-- Owner 12/04: "i need a standard text to send to those interested in coaching. explain they start as vol and
-- also start onboarding to be eligible to be paid. give them current youth schedule and then ask them to
-- select any slots they can commit to each week."
--
-- A chip on every lead card (tier 'all') on #leads. Nothing in it goes stale:
--   {coach_slots}     numbered youth-only practice sessions, read off the live calendar (fh_practice_sessions:
--                     weekday + start, next 4 weeks). Youth only = every team on the session is in a section
--                     volunteers help (volunteer_shifts.helps_section_id), so the u15+/u16+ sessions shared with
--                     the men are left out.
--   {volunteer_steps} / {paid_steps}  the onboarding_steps labels of those two stages.
-- Served by GET /api/leads/coach-copy (fh_lead_coach_copy()). Change the words by migration.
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
         WHERE cardinality(ps.team_ids) > 0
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

INSERT INTO message_templates (category, label, kind, tier, client_side, subject, body)
SELECT 'System', 'Lead 🧑‍🏫 Coaching — wants to coach (start as volunteer, onboard to be paid, pick slots)',
       'lead_coach_interest', 'all', true, 'Coaching at Lighthouse 1893',
       $b$Hi {first} — thanks for wanting to coach with Lighthouse 1893!

How it works:
1) You start right away as a volunteer coach at our youth practices.
2) At the same time you start onboarding, so you can be paid once it's done. First the clearances every youth coach needs:
{volunteer_steps}
Then, to be paid:
{paid_steps}
I'll send you a link where you upload each one.

Youth practices every week:
{coach_slots}

Reply with the numbers of every slot you can commit to each week (e.g. "1, 4, 7").
— {coachFirst}$b$
WHERE NOT EXISTS (SELECT 1 FROM message_templates WHERE kind = 'lead_coach_interest' AND tier = 'all');

COMMIT;
