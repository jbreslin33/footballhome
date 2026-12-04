-- 5353 (2026-12-04) — APSL TeamPass lists Mars Milligan (22445) as
-- "Marcela Milligan", so the name never linked and Game Center showed
-- ⛔ Not On Roster for APSL (owner 12/04 "yes that is mars").

INSERT INTO official_roster_aliases (source_id, name_key, person_id, note)
VALUES (1, fh_name_key('Marcela Milligan'), 22445, 'TeamPass has Marcela; we have Mars')
ON CONFLICT (source_id, name_key) DO NOTHING;

-- re-run the match trigger over the stored list
UPDATE official_roster_names SET full_name = full_name WHERE source_id = 1;

-- the grant the next 🌐 pull would make (mig 769 rule)
UPDATE team_persons tp
   SET roster_status_id = (SELECT id FROM roster_statuses WHERE code = 'on_roster')
  FROM official_roster_sources s
 WHERE s.id = 1 AND tp.team_id = s.team_id AND tp.removed_at IS NULL
   AND tp.person_id = 22445
   AND (tp.roster_status_id IS NULL OR tp.roster_status_id IN
         (SELECT id FROM roster_statuses WHERE code IN
           ('not_on_roster','awaiting_approval','needs_itc','submitted_itc',
            'needs_transfer','awaiting_transfer','awaiting_roster_spot',
            'needs_docs','has_docs')));
