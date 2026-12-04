-- 5355 (2026-12-04) — #leads keeps a swapped form's leads on the Active list.
-- Owner 12/04: "the leads page 'reset' on us. it should show leads from the
-- previous version before we changed the best time to contact."
-- Active = forms a live ad points at (lead_forms, rewritten on every Meta
-- check).  Mig 5349 gave the three year-round ads new forms and archived the
-- old ones, so their 108 leads fell to Inactive.  A form that was replaced
-- by a new form is the same funnel: record the swap here, and Active reads
-- lead_forms_current = live forms + every form whose replacement chain
-- reaches one.  The next form swap adds a row here in its own migration.
BEGIN;

CREATE TABLE IF NOT EXISTS lead_form_replacements (
    form_id             TEXT PRIMARY KEY,
    replaced_by_form_id TEXT NOT NULL,
    replaced_at         TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    note                TEXT,
    CHECK (form_id <> replaced_by_form_id)
);
COMMENT ON TABLE lead_form_replacements IS 'mig 5355: an archived Meta lead form and the form that took its place on the same ad; its leads stay Active on #leads while the chain reaches a live form.';

CREATE OR REPLACE VIEW lead_forms_current AS
WITH RECURSIVE cur(form_id) AS (
    SELECT form_id FROM lead_forms
    UNION
    SELECT r.form_id FROM lead_form_replacements r JOIN cur ON cur.form_id = r.replaced_by_form_id
)
SELECT form_id FROM cur;
COMMENT ON VIEW lead_forms_current IS 'mig 5355: live lead forms plus every form they replaced (lead_form_replacements) — the #leads Active set.';

INSERT INTO lead_form_replacements (form_id, replaced_by_form_id, replaced_at, note)
VALUES ('1104907468985240', '1148117477827143', '2026-12-04', 'mig 5349: youth year-round, form without best time'),
       ('2156338988574123', '1690675415738382', '2026-12-04', 'mig 5349: men year-round, form without best time'),
       ('1105264069085795', '3144400655753749', '2026-12-04', 'mig 5349: women year-round, form without best time')
ON CONFLICT (form_id) DO NOTHING;

COMMIT;
