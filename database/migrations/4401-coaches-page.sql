-- 4401: 👥 Coaches — the coach directory (owner 12/04: "a coaches screen …
-- with all my coaches and info"; picked contact + teams + sessions, pay +
-- hours, AND clearances with expiry).
--
-- No new page: #coach-schedule becomes "Coaches" and gains a first pill,
-- 👥 Coaches (admin only), beside 📅 Week / 🕒 By session / 👤 By coach.
-- Coaches cut across teams (James is on every one), so #teams stays the
-- per-team roster and this is the one place a coach's paperwork lives.
--
--   coach_clearance_kinds  what paperwork exists, who needs it, how long it
--                          lasts, where to get it — rows, changed by migration
--   coach_clearances       one row per coach × kind: completed / expires /
--                          level (licences) / note.  Expiry defaults from
--                          renew_months when the admin leaves it blank.
--
-- Status per chip (server-side, GET /api/coach-schedule/coaches):
--   ok · soon (expires within warn_days) · expired · missing (required and
--   no row) · none (optional, no row).  required_for 'youth' = the coach is
--   on any active Boys/Girls team; 'all' = every coach; NULL = optional.

CREATE TABLE IF NOT EXISTS coach_clearance_kinds (
    code          text PRIMARY KEY,
    label         text NOT NULL,
    icon          text NOT NULL DEFAULT '📄',
    required_for  text CHECK (required_for IN ('youth', 'all')),
    renew_months  integer CHECK (renew_months > 0),      -- NULL = never expires
    warn_days     integer NOT NULL DEFAULT 60,
    has_level     boolean NOT NULL DEFAULT false,        -- licences carry a level (D, C …)
    link_url      text,                                   -- where a coach gets it
    sort_order    integer NOT NULL DEFAULT 0,
    is_active     boolean NOT NULL DEFAULT true
);
COMMENT ON TABLE coach_clearance_kinds IS 'mig 4401: coach paperwork kinds (who needs it, renewal, link) for the 👥 Coaches pill.';

CREATE TABLE IF NOT EXISTS coach_clearances (
    id            serial PRIMARY KEY,
    coach_id      integer NOT NULL REFERENCES coaches(id) ON DELETE CASCADE,
    kind_code     text    NOT NULL REFERENCES coach_clearance_kinds(code),
    completed_on  date,
    expires_on    date,
    level         text,
    note          text,
    updated_by    integer REFERENCES users(id) ON DELETE SET NULL,
    updated_at    timestamptz NOT NULL DEFAULT now(),
    UNIQUE (coach_id, kind_code)
);
COMMENT ON TABLE coach_clearances IS 'mig 4401: one row per coach × clearance kind (completed / expires / level / note).';

-- Pennsylvania: anyone with direct contact with children needs the three
-- clearances (PSP criminal record, DHS child abuse, FBI fingerprints),
-- renewed every 60 months.  A volunteer who has lived in PA the whole past
-- 10 years may sign a disclosure instead of the FBI check — note it on the
-- row.  SafeSport + concussion are yearly; licence and CPR are optional.
INSERT INTO coach_clearance_kinds (code, label, icon, required_for, renew_months, warn_days, has_level, link_url, sort_order) VALUES
  ('safesport',      'SafeSport',            '🛡️', 'youth', 12,   45, false, 'https://safesporttrained.org',          10),
  ('pa_child_abuse', 'PA Child Abuse',       '🧒', 'youth', 60,   60, false, 'https://www.compass.state.pa.us/cwis',  20),
  ('pa_psp',         'PA State Police',      '🚓', 'youth', 60,   60, false, 'https://epatch.pa.gov',                 30),
  ('pa_fbi',         'FBI Fingerprints',     '🖐️', 'youth', 60,   60, false, 'https://uenroll.identogo.com',          40),
  ('concussion',     'Concussion course',    '🧠', 'youth', 12,   45, false, 'https://www.cdc.gov/heads-up/',         50),
  ('license',        'Coaching licence',     '🎓', NULL,    NULL, 60, true,  'https://learning.ussoccer.com',         60),
  ('cpr',            'CPR / First Aid',      '❤️', NULL,    24,   45, false, NULL,                                    70)
ON CONFLICT (code) DO NOTHING;

-- The menu entry is now the coach page.
UPDATE menu_pages SET label = 'Coaches', icon = '🧑‍🏫' WHERE code = 'coach-schedule';

-- Words (client-side, read through MessageCopy kind coach_schedule).
INSERT INTO message_templates (category, label, kind, tier, subject, body, sort_order, is_active, client_side, is_public)
SELECT 'Coach Schedule', v.l, 'coach_schedule', v.t, NULL, v.b, v.o, true, true, false
  FROM (VALUES
    ('pill_coaches',   'Pill: coaches directory',     '👥 Coaches', 29),
    ('contact',        'Coach card: contact button',  '📇 Contact', 79),
    ('coaches_hint',   'Coaches pill hint',           'Every coach: contact, teams, sessions, pay and paperwork. Tap a paperwork chip to update it.', 80),
    ('need_papers',    'Strip: coaches short on paperwork', '⚠ {n} of {total} coaches need paperwork', 81),
    ('all_papers',     'Strip: all paperwork current', '✅ Everyone''s paperwork is current', 82),
    ('sec_M',          'Section: Mens',               'Men''s', 83),
    ('sec_W',          'Section: Womens',             'Women''s', 84),
    ('sec_B',          'Section: Boys',               'Youth', 85),
    ('sec_G',          'Section: Girls',              'Girls', 86),
    ('team_count',     'Teams in a section',          '{section} · {n} teams', 87),
    ('pay_rate',       'Pay line',                    '💵 ${rate}/hr · {basis}', 88),
    ('basis_weekly',   'Pay basis: weekly',           'weekly invoice', 89),
    ('basis_games',    'Pay basis: games',            'per game', 90),
    ('pay_none',       'No pay set',                  '💵 No pay set (volunteer)', 91),
    ('pay_ytd',        'Hours + labor pay invoiced since budget year start', '{hours} h · ${paid} pay invoiced since {start}', 92),
    ('sessions_lbl',   'Sessions line label',         '🕒', 93),
    ('st_ok',          'Paperwork: current',          'to {date}', 94),
    ('st_forever',     'Paperwork: done, no expiry',  '✓', 95),
    ('st_soon',        'Paperwork: expiring',         'expires {date}', 96),
    ('st_expired',     'Paperwork: expired',          'expired {date}', 97),
    ('st_missing',     'Paperwork: missing',          'missing', 98),
    ('st_none',        'Paperwork: optional, none',   '+', 99),
    ('ed_completed',   'Edit: completed date',        'Completed', 100),
    ('ed_expires',     'Edit: expires date',          'Expires (blank = from completed)', 101),
    ('ed_level',       'Edit: licence level',         'Level (Grassroots, D, C, B, A …)', 102),
    ('ed_note',        'Edit: note',                  'Note', 103),
    ('ed_save',        'Edit: save',                  'Save', 104),
    ('ed_remove',      'Edit: remove',                'Remove', 105),
    ('ed_cancel',      'Edit: cancel',                'Cancel', 106),
    ('ed_get',         'Edit: where to get it',       'Where to get it ↗', 107),
    ('ed_required',    'Edit: required note',         'Required for {who}', 108),
    ('who_youth',      'Required for: youth coaches', 'youth coaches', 109),
    ('who_all',        'Required for: all coaches',   'every coach', 110)
  ) AS v(t, l, b, o)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = 'coach_schedule' AND m.tier = v.t);
