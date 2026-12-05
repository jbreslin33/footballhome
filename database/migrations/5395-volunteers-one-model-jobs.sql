-- 5395 (2026-12-05) — 🙋 One volunteer model: every volunteer has a JOB and
-- works it to have that month's dues waived; 🎓 scholarship is the only
-- free pass.
--
-- Owner 12/05, seeing Dylan Martinez alone on #tuition's volunteer ledger
-- while Victor & co. sat on a flat $0: "we need to treat them all the same.
-- they need to work slots. unless they are scholarships. so we need on
-- person to have make vol, schol, etc. and vol should have a job. coach,
-- men or youth, women etc. or physio. like sagustume and corredor are vol
-- physios so they should see apsl home games as a 'job' like coaches" →
-- "corredor is both, clean slate dec 1, build it".
--
-- What changes:
--   * volunteer_jobs — the catalogue (rows, never code).  covers = 'slots'
--     (coach practices: the slots a player picked on #my, or their 🟢
--     sessions on 📋 Coach schedule) or 'games' (league/home filter: Physio
--     and Streaming = APSL home games).
--   * club_volunteers stays THE "is a volunteer" row (everything that reads
--     it keeps working) and gains started_on (the ledger's first day) and
--     request_id (a player's own slot pick, mig 1461).  club_volunteer_jobs
--     holds each volunteer's job(s) — Corredor has two.
--   * A volunteer's balance is no longer forced to $0: it is LeagueApps'
--     balance, like everyone's.  The #tuition ledger says bill or waive each
--     month (owner bills by hand on the first Friday).  #payments still files
--     them under 🙋 Volunteer with no automatic notices.
--   * Clean slate Dec 1: whatever a current volunteer owed in LeagueApps
--     today is forgiven FH-side (dues_forgiveness) — Tolu Asekun-Masha's $35
--     and Dylan Martinez's Dec 4 bill ($35, billed the day before he was
--     approved).  Every ledger starts 2026-12-01.
--   * club_scholarships — a club-side 🎓 Scholarship (free, no job), beside
--     the LeagueApps $0 (NA_FREE) one that already counted.
--   * Approved slot picks (Dylan) become club_volunteers rows with the Youth
--     coach job, so there is ONE list.
BEGIN;

-- ── Jobs ─────────────────────────────────────────────────────────────────
CREATE TABLE IF NOT EXISTS volunteer_jobs (
    id               serial  PRIMARY KEY,
    club_id          integer NOT NULL,
    code             text    NOT NULL UNIQUE,
    label            text    NOT NULL,
    covers           text    NOT NULL CHECK (covers IN ('slots', 'games')),
    club_section_id  integer REFERENCES club_sections(id),   -- whose practices / games
    league           text,                                    -- games: fh_events.league (NULL = any)
    home_only        boolean NOT NULL DEFAULT false,          -- games: home games only
    event_kinds      text[]  NOT NULL DEFAULT '{match}',      -- games: which fh_events.kind
    sort_order       integer NOT NULL DEFAULT 0,
    is_active        boolean NOT NULL DEFAULT true
);
COMMENT ON TABLE volunteer_jobs IS
  'mig 5395: what a volunteer works instead of paying dues. covers=slots → coach practices (picked slots or 🟢 coach-schedule sessions); covers=games → every matching game (league / home_only / section). Add a job = insert a row.';

INSERT INTO volunteer_jobs (club_id, code, label, covers, club_section_id, league, home_only, sort_order)
SELECT 134, v.code, v.label, v.covers, cs.id, v.league, v.home_only, v.sort_order
  FROM (VALUES
    ('youth_coach',  '🧑‍🏫 Youth coach',   'slots', 'Boys',   NULL,   false, 10),
    ('mens_coach',   '🧑‍🏫 Men''s coach',   'slots', 'Mens',   NULL,   false, 20),
    ('womens_coach', '🧑‍🏫 Women''s coach', 'slots', 'Womens', NULL,   false, 30),
    ('physio',       '🩺 Physio',           'games', 'Mens',   'APSL', true,  40),
    ('streaming',    '🎥 Streaming',        'games', 'Mens',   'APSL', true,  50)
  ) AS v(code, label, covers, section, league, home_only, sort_order)
  JOIN club_sections cs ON cs.name = v.section
ON CONFLICT (code) DO NOTHING;

ALTER TABLE club_volunteers ADD COLUMN IF NOT EXISTS started_on date NOT NULL DEFAULT CURRENT_DATE;
ALTER TABLE club_volunteers ADD COLUMN IF NOT EXISTS request_id integer REFERENCES volunteer_requests(id) ON DELETE SET NULL;
COMMENT ON COLUMN club_volunteers.started_on IS 'mig 5395: first day of the volunteer ledger (months before it are not judged).';
COMMENT ON COLUMN club_volunteers.request_id IS 'mig 5395: the approved #my slot pick (volunteer_requests, mig 1461) whose slots they work, if they came that way.';

CREATE TABLE IF NOT EXISTS club_volunteer_jobs (
    person_id  integer NOT NULL REFERENCES club_volunteers(person_id) ON DELETE CASCADE,
    job_id     integer NOT NULL REFERENCES volunteer_jobs(id),
    created_at timestamptz NOT NULL DEFAULT now(),
    PRIMARY KEY (person_id, job_id)
);
COMMENT ON TABLE club_volunteer_jobs IS 'mig 5395: each volunteer''s job(s). Set on the ⋯ sheet 👤 Person.';

-- ── Scholarship (club-side) ──────────────────────────────────────────────
CREATE TABLE IF NOT EXISTS club_scholarships (
    person_id  integer PRIMARY KEY REFERENCES persons(id) ON DELETE CASCADE,
    note       text,
    created_at timestamptz NOT NULL DEFAULT now()
);
COMMENT ON TABLE club_scholarships IS 'mig 5395: 🎓 Scholarship set on the ⋯ sheet — plays free, no job, no dues (beside a LeagueApps $0 NA_FREE registration, which also counts).';

CREATE OR REPLACE FUNCTION fh_dues_scholarship(p_person integer) RETURNS boolean
LANGUAGE sql STABLE AS $$
    SELECT CASE WHEN EXISTS (SELECT 1 FROM club_scholarships s WHERE s.person_id = p_person) THEN true
                ELSE (SELECT bool_and(m.la_payment_status = 'NA_FREE')
                        FROM person_la_memberships m
                        JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
                       WHERE m.person_id = p_person AND m.ended_at IS NULL
                         AND lp.variant IN ('active', 'pickup') AND lp.is_membership
                      HAVING count(*) > 0) END
$$;

-- ── Forgiveness (clean slate) ────────────────────────────────────────────
CREATE TABLE IF NOT EXISTS dues_forgiveness (
    id                       serial  PRIMARY KEY,
    person_la_membership_id  integer NOT NULL REFERENCES person_la_memberships(id) ON DELETE CASCADE,
    cents                    integer NOT NULL CHECK (cents > 0),
    reason                   text    NOT NULL,
    created_at               timestamptz NOT NULL DEFAULT now()
);
COMMENT ON TABLE dues_forgiveness IS
  'mig 5395: LeagueApps balance the club forgave FH-side (LA is read-only). fh_dues_balance_usd subtracts it per membership. Clear it in LA too when you can, then delete the row.';

-- Balance: LA − forgiven − pending bank.  Zero only for 🎓 / 🩹 (a
-- volunteer's billed month is owed like anyone's — mig 5395).
CREATE OR REPLACE FUNCTION fh_dues_balance_usd(p_person_id integer) RETURNS numeric
LANGUAGE sql STABLE AS $$
  SELECT COALESCE(SUM(CASE WHEN m.la_amount_owed_cents > m.la_amount_paid_cents
                           THEN GREATEST(0, (m.la_amount_owed_cents - m.la_amount_paid_cents) / 100.0
                                            - fh_membership_pending_bank_usd(m.id)
                                            - COALESCE((SELECT SUM(f.cents) FROM dues_forgiveness f
                                                         WHERE f.person_la_membership_id = m.id), 0) / 100.0)
                           ELSE 0 END), 0)
    FROM person_la_memberships m
    JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
   WHERE m.person_id = p_person_id AND m.ended_at IS NULL
     AND lp.variant IN ('active', 'inactive', 'pickup') AND lp.is_membership   -- pickup = club member for dues (mig 1240)
     AND COALESCE(fh_dues_free_reason(p_person_id), 'volunteer') = 'volunteer'  -- 🎓 / 🩹 owe nothing (mig 5395)
$$;

-- A volunteer stays eligible and is never a dues alternate (mig 1461, now
-- every volunteer).
CREATE OR REPLACE FUNCTION fh_dues_blocks_eligibility(p_person_id integer, p_club_id integer DEFAULT 134, p_on date DEFAULT CURRENT_DATE)
RETURNS boolean LANGUAGE sql STABLE AS $$
  SELECT EXISTS (
    SELECT 1
      FROM team_persons tp
      JOIN teams t ON t.id = tp.team_id
     CROSS JOIN LATERAL (
           SELECT dp.blocks_eligibility
             FROM dues_policies dp
            WHERE dp.club_id = p_club_id
              AND (dp.club_section_id IS NULL OR dp.club_section_id = t.club_section_id)
              AND dp.effective_from <= p_on
            ORDER BY (dp.club_section_id IS NOT NULL) DESC, dp.effective_from DESC
            LIMIT 1) pol
     WHERE tp.person_id = p_person_id
       AND tp.removed_at IS NULL
       AND t.club_id = p_club_id
       AND t.club_section_id IS NOT NULL
       AND pol.blocks_eligibility)
  AND NOT fh_is_volunteer(p_person_id)                                -- mig 1461 → 5395
$$;

CREATE OR REPLACE FUNCTION fh_dues_alternate(p_person_id integer, p_club_id integer DEFAULT 134)
RETURNS boolean LANGUAGE sql STABLE AS $$
  SELECT COALESCE(fh_dues_balance_usd(p_person_id), 0) > 0
     AND fh_dues_selection_policy(p_person_id, p_club_id)
     AND NOT fh_is_volunteer(p_person_id)                             -- mig 1461 → 5395
$$;

-- The "volunteer instead" offer is for people who aren't one yet.
CREATE OR REPLACE FUNCTION fh_volunteer_offer(p_person integer) RETURNS boolean
LANGUAGE sql STABLE AS $$
    SELECT COALESCE(fh_dues_balance_usd(p_person), 0) > 0
       AND fh_dues_free_reason(p_person) IS NULL
       AND NOT fh_is_volunteer(p_person)
       AND EXISTS (SELECT fh_volunteer_sections(p_person))
$$;

-- ── Games a volunteer works (Physio / Streaming) ─────────────────────────
-- Who works THIS game, and as what ("🩺 Physio · 🎥 Streaming").  Slot jobs
-- are coaches already (team_coaches + schedules) and are not repeated here.
CREATE OR REPLACE FUNCTION fh_event_volunteer_people(p_fh_event_id bigint)
RETURNS TABLE (person_id integer, jobs text) LANGUAGE sql STABLE AS $$
    SELECT cv.person_id, string_agg(vj.label, ' · ' ORDER BY vj.sort_order)
      FROM fh_events fe
      JOIN volunteer_jobs vj ON vj.is_active AND vj.covers = 'games'
                            AND fe.kind = ANY (vj.event_kinds)
                            AND (vj.league IS NULL OR fe.league = vj.league)
                            AND (NOT vj.home_only OR fe.is_home IS TRUE)
      JOIN club_volunteer_jobs cj ON cj.job_id = vj.id
      JOIN club_volunteers cv ON cv.person_id = cj.person_id
     WHERE fe.id = p_fh_event_id
       AND (vj.club_section_id IS NULL
            OR EXISTS (SELECT 1 FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id
                        WHERE fet.fh_event_id = fe.id AND t.club_section_id = vj.club_section_id))
     GROUP BY cv.person_id
$$;

CREATE OR REPLACE FUNCTION fh_event_volunteering(p_fh_event_id bigint, p_person_id integer)
RETURNS boolean LANGUAGE sql STABLE AS $$
    SELECT EXISTS (SELECT 1 FROM fh_event_volunteer_people(p_fh_event_id) v WHERE v.person_id = p_person_id)
$$;

-- ── What a volunteer had to work, for the ledger ─────────────────────────
-- One row per duty occurrence (practices that share a start count once):
--   slot  — a practice on a slot they picked (#my, mig 1461) or on one of
--           their 🟢 sessions (📋 Coach schedule, mig 1634) — slot jobs only
--   game  — a game one of their game jobs covers
-- attended = present/late mark; told_ahead = ✗ before the start, excused,
-- or someone covered for them; marked = any attendance mark.
CREATE OR REPLACE FUNCTION fh_volunteer_duties(p_person integer, p_from timestamptz, p_to timestamptz)
RETURNS TABLE (day date, kind text, starts_at time, minutes integer, first_start timestamptz,
               attended boolean, absent boolean, told_ahead boolean, marked boolean)
LANGUAGE sql STABLE AS $$
    WITH v AS (SELECT * FROM club_volunteers WHERE person_id = p_person),
    slot_job AS (SELECT EXISTS (SELECT 1 FROM club_volunteer_jobs cj JOIN volunteer_jobs vj ON vj.id = cj.job_id
                                 WHERE cj.person_id = p_person AND vj.covers = 'slots') AS yes),
    ev AS (
        -- picked slots, on the section the pick helps
        SELECT 'slot'::text AS kind, fe.id AS fe_id, ge.starts_at, ge.ends_at, s.minutes
          FROM v
          JOIN volunteer_requests r ON r.id = v.request_id
          JOIN volunteer_request_slots s ON s.request_id = r.id
          JOIN teams t ON t.club_section_id = r.helps_section_id AND t.is_active
          JOIN fh_event_teams fet ON fet.team_id = t.id
          JOIN fh_events fe ON fe.id = fet.fh_event_id AND fe.kind = 'practice'
          JOIN gcal_events ge ON ge.id = fe.gcal_event_id
                             AND ge.starts_at >= p_from AND ge.starts_at < p_to
                             AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
                             AND extract(isodow FROM ge.starts_at AT TIME ZONE 'America/New_York')::smallint = s.isodow
                             AND (ge.starts_at AT TIME ZONE 'America/New_York')::time = s.starts_at
         WHERE (SELECT yes FROM slot_job)
        UNION
        -- 🟢 sessions on 📋 Coach schedule, on the teams they coach
        SELECT 'slot', fe.id, ge.starts_at, ge.ends_at,
               GREATEST(0, round(extract(epoch FROM ge.ends_at - ge.starts_at) / 60))::int
          FROM coaches c
          JOIN coach_session_plans pl ON pl.coach_id = c.id
          JOIN coach_sessions x ON x.coach_id = c.id
          JOIN team_coaches tc ON tc.coach_id = c.id AND tc.ended_at IS NULL
          JOIN fh_event_teams fet ON fet.team_id = tc.team_id
          JOIN fh_events fe ON fe.id = fet.fh_event_id AND fe.kind = 'practice'
          JOIN gcal_events ge ON ge.id = fe.gcal_event_id
                             AND ge.starts_at >= GREATEST(p_from, pl.starts_at) AND ge.starts_at < p_to
                             AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
                             AND extract(isodow FROM ge.starts_at AT TIME ZONE 'America/New_York')::int = x.isodow
                             AND (ge.starts_at AT TIME ZONE 'America/New_York')::time = x.starts_at
         WHERE c.person_id = p_person AND (SELECT yes FROM slot_job)
        UNION
        -- games a game job covers
        SELECT 'game', fe.id, ge.starts_at, ge.ends_at,
               GREATEST(0, round(extract(epoch FROM ge.ends_at - ge.starts_at) / 60))::int
          FROM club_volunteer_jobs cj
          JOIN volunteer_jobs vj ON vj.id = cj.job_id AND vj.is_active AND vj.covers = 'games'
          JOIN fh_events fe ON fe.kind = ANY (vj.event_kinds)
                           AND (vj.league IS NULL OR fe.league = vj.league)
                           AND (NOT vj.home_only OR fe.is_home IS TRUE)
          JOIN gcal_events ge ON ge.id = fe.gcal_event_id
                             AND ge.starts_at >= p_from AND ge.starts_at < p_to
                             AND ge.deleted_at IS NULL AND ge.status IS DISTINCT FROM 'cancelled'
         WHERE cj.person_id = p_person
           AND (vj.club_section_id IS NULL
                OR EXISTS (SELECT 1 FROM fh_event_teams fet JOIN teams t ON t.id = fet.team_id
                            WHERE fet.fh_event_id = fe.id AND t.club_section_id = vj.club_section_id))
    )
    SELECT (ev.starts_at AT TIME ZONE 'America/New_York')::date,
           ev.kind,
           (ev.starts_at AT TIME ZONE 'America/New_York')::time,
           max(ev.minutes),
           min(ev.starts_at),
           bool_or(att.status IN ('present', 'late')),
           bool_or(att.status = 'absent'),
           bool_or(att.status = 'excused'
                   OR (rv.response = 'no' AND rv.responded_at < ev.starts_at)
                   OR EXISTS (SELECT 1 FROM coach_covers cc JOIN coaches c ON c.id = cc.coach_id
                               WHERE cc.fh_event_id = ev.fe_id AND cc.status = 'covered' AND c.person_id = p_person)),
           bool_or(att.status IS NOT NULL)
      FROM ev
      LEFT JOIN fh_event_attendance att ON att.fh_event_id = ev.fe_id AND att.person_id = p_person
      LEFT JOIN fh_event_rsvps rv ON rv.fh_event_id = ev.fe_id AND rv.person_id = p_person
     GROUP BY 1, 2, 3
     ORDER BY 1, 3
$$;

-- ── Data: one list, jobs, Dec 1 ──────────────────────────────────────────
-- Approved slot picks (Dylan Martinez, request 4) join the one list.
INSERT INTO club_volunteers (person_id, helps_with, started_on, request_id)
SELECT r.person_id, NULL, DATE '2026-12-01', r.id
  FROM volunteer_requests r
 WHERE r.status = 'approved'
ON CONFLICT (person_id) DO UPDATE SET request_id = EXCLUDED.request_id;

UPDATE club_volunteers SET started_on = DATE '2026-12-01';

-- Jobs (owner 12/05).  Mwakatika and Rojas have no job on file: the sheet
-- and the ledger flag them until one is picked.
INSERT INTO club_volunteer_jobs (person_id, job_id)
SELECT v.person_id, j.id
  FROM (VALUES
    (22397, 'youth_coach'),   -- Anthony Acevedo
    (3509,  'youth_coach'),   -- Ali Salah Alshami
    (22598, 'youth_coach'),   -- Tolu Asekun-Masha
    (22301, 'youth_coach'),   -- Victor Baidal
    (22433, 'youth_coach'),   -- Sheldon Rhoden
    (22311, 'youth_coach'),   -- Dylan Martinez (his #my slot pick)
    (3508,  'physio'),        -- Anthony Sagustume
    (22221, 'physio'),        -- Yancarlo Corredor — "corredor is both"
    (22221, 'streaming')
  ) AS v(person_id, code)
  JOIN volunteer_jobs j ON j.code = v.code
 WHERE EXISTS (SELECT 1 FROM club_volunteers cv WHERE cv.person_id = v.person_id)
ON CONFLICT DO NOTHING;

-- Clean slate: forgive what each volunteer owes LeagueApps right now.
INSERT INTO dues_forgiveness (person_la_membership_id, cents, reason)
SELECT m.id,
       round(((m.la_amount_owed_cents - m.la_amount_paid_cents) / 100.0 - fh_membership_pending_bank_usd(m.id)) * 100)::int,
       'Volunteer clean slate 2026-12-01 (owner 12/05, mig 5395)'
  FROM club_volunteers cv
  JOIN person_la_memberships m ON m.person_id = cv.person_id AND m.ended_at IS NULL
  JOIN leagueapps_programs lp ON lp.program_id = m.la_program_id
                             AND lp.variant IN ('active', 'inactive', 'pickup') AND lp.is_membership
 WHERE round(((m.la_amount_owed_cents - m.la_amount_paid_cents) / 100.0 - fh_membership_pending_bank_usd(m.id)) * 100) > 0
   AND NOT EXISTS (SELECT 1 FROM dues_forgiveness f WHERE f.person_la_membership_id = m.id);

-- ── Words ────────────────────────────────────────────────────────────────
UPDATE message_templates SET body = '— {date}: nothing to work that week', updated_at = now()
 WHERE kind = 'volunteer_shift' AND tier = 'week_off' AND is_active;
UPDATE message_templates SET body = '🙋 Volunteers — this month · everyone works a job; 🎓 scholarships don''t', updated_at = now()
 WHERE kind = 'volunteer_shift' AND tier = 'ledger_heading' AND is_active;
UPDATE message_templates SET body = '🙋 Volunteer since {since} — works their job, dues waived each month they do', updated_at = now()
 WHERE kind = 'player_sheet' AND tier = 'volunteer_on' AND is_active;

INSERT INTO message_templates (category, label, kind, tier, body, sort_order, client_side)
SELECT v.category, v.label, v.kind, v.tier, v.body, v.sort_order, true
  FROM (VALUES
    ('Payments', 'Volunteer ledger — month with nothing to work', 'volunteer_shift', 'month_none',
     '{month}: nothing to work — not billed', 140),
    ('Payments', 'Volunteer ledger — flag: no job', 'volunteer_shift', 'flag_no_job',
     '⚠️ No job — pick one on their ⋯ sheet, 👤 Person', 141),
    ('Payments', 'Volunteer ledger — flag: slot job with no slots', 'volunteer_shift', 'flag_no_slots',
     '⚠️ No slots yet — give them 🟢 sessions on 📋 Coach schedule', 142),
    ('Payments', 'Volunteer ledger — line under the name ({jobs}, {slots}, {owed})', 'volunteer_shift', 'ledger_line',
     '{jobs}{slots} · {owed} owed', 143),
    ('Payments', 'Volunteer card on #my — a volunteer with a job ({jobs})', 'volunteer_shift', 'approved_job',
     'You''re a club volunteer: {jobs}. It''s on your 📅 Calendar next to your own practices and games. Work it every week and that month''s dues are waived.', 144),
    ('Payments', 'Week line — games part ({done} of {n})', 'volunteer_shift', 'week_games',
     '{done} of {n} games', 145),
    ('Player sheet', 'Dues status heading', 'player_sheet', 'dues_heading', 'Dues', 300),
    ('Player sheet', 'Dues status — pays', 'player_sheet', 'dues_pays', '💳 Pays dues', 301),
    ('Player sheet', 'Dues status — volunteer', 'player_sheet', 'dues_volunteer', '🙋 Volunteer', 302),
    ('Player sheet', 'Dues status — scholarship', 'player_sheet', 'dues_scholarship', '🎓 Scholarship', 303),
    ('Player sheet', 'Dues status — line: pays', 'player_sheet', 'dues_line_pays', 'Pays dues', 304),
    ('Player sheet', 'Dues status — line: club scholarship', 'player_sheet', 'dues_line_scholarship',
     '🎓 Scholarship — plays free, no job, no dues', 305),
    ('Player sheet', 'Dues status — line: LeagueApps $0 scholarship', 'player_sheet', 'dues_line_scholarship_la',
     '🎓 Scholarship — $0 LeagueApps registration', 306),
    ('Player sheet', 'Dues status — confirm ({status})', 'player_sheet', 'dues_confirm', 'Tap again — {status}', 307),
    ('Player sheet', 'Volunteer job heading', 'player_sheet', 'jobs_heading', 'Job — what they work instead of paying', 308),
    ('Player sheet', 'Volunteer with no job', 'player_sheet', 'jobs_none',
     '⚠️ Pick a job — volunteers work it to have dues waived', 309),
    ('Player sheet', 'Volunteer slot job — where the slots come from ({slots})', 'player_sheet', 'jobs_slots',
     'Slots: {slots}', 310),
    ('Player sheet', 'Volunteer slot job — no slots yet', 'player_sheet', 'jobs_slots_none',
     'Slots: none yet — give them 🟢 sessions on 📋 Coach schedule', 311),
    ('Player sheet', 'Dues status saved', 'player_sheet', 'dues_saved', 'Saved.', 312)
  ) AS v(category, label, kind, tier, body, sort_order)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates t WHERE t.kind = v.kind AND t.tier = v.tier AND t.is_active);

COMMIT;
