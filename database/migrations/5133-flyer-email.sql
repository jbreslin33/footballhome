-- 5133 — ✉️ Email a flyer straight from #flyers (FlyerEmailController).
-- Owner 2026-11-29: "i should be able to email to vazquez and lopez" — the 🏫 school handout (mig 5097),
-- whose to-do (mig 5097, link mig 5127) was "email Joseph Vazquez and Mike Lopez the youth flyer".
--
--   flyer_email_recipients   who a preset usually goes to (the ✉️ panel's tick list); add people by row
--   flyer_emails             every send, ok or not (the panel shows "sent <date>" from it)
--   message_templates        flyer_email/<preset key> = subject + body ({first}, {sender});
--                            flyer_ui/* = the panel's words
BEGIN;

CREATE TABLE IF NOT EXISTS flyer_email_recipients (
    flyer_key  text NOT NULL,
    person_id  integer NOT NULL REFERENCES persons(id) ON DELETE CASCADE,
    sort_order integer NOT NULL DEFAULT 0,
    PRIMARY KEY (flyer_key, person_id)
);

CREATE TABLE IF NOT EXISTS flyer_emails (
    id              bigserial PRIMARY KEY,
    flyer_key       text NOT NULL,
    person_id       integer REFERENCES persons(id) ON DELETE SET NULL,
    email           text,
    sent_by_user_id integer,
    ok              boolean NOT NULL,
    error           text,
    sent_at         timestamptz NOT NULL DEFAULT now()
);

-- The school handout → Joseph Vazquez (22277) and Michael Lopez (22439).
INSERT INTO flyer_email_recipients (flyer_key, person_id, sort_order) VALUES
  ('youth-schools', 22277, 1),
  ('youth-schools', 22439, 2)
ON CONFLICT DO NOTHING;

INSERT INTO message_templates (category, label, kind, tier, subject, body, client_side, sort_order)
SELECT v.category, v.label, v.kind, v.tier, v.subject, v.body, v.cs, v.so FROM (VALUES
  ('Flyers', 'Flyer email: school handout ({first}, {sender})', 'flyer_email', 'youth-schools',
   'Lighthouse youth soccer flyer for schools',
   E'Hi {first},\n\nAttached is our youth soccer flyer for schools: boys and girls, Pre-K through 12th grade, every level welcome. Could you print some and hand them out at the schools? The QR codes go straight to Boys Club and Girls Club registration.\n\nThanks!\n{sender}', false, 1),
  ('Flyers', 'Flyer preview: email button', 'flyer_ui', 'email', NULL, '✉️ Email', true, 1),
  ('Flyers', 'Flyer email panel: heading', 'flyer_ui', 'email_head', NULL, 'Email this flyer (the PNG is attached)', true, 2),
  ('Flyers', 'Flyer email panel: send button ({n})', 'flyer_ui', 'email_send', NULL, '✉️ Send to {n}', true, 3),
  ('Flyers', 'Flyer email panel: sending', 'flyer_ui', 'email_busy', NULL, 'Sending…', true, 4),
  ('Flyers', 'Flyer email panel: sent ({names})', 'flyer_ui', 'email_sent', NULL, '✅ Sent to {names}', true, 5),
  ('Flyers', 'Flyer email panel: last sent ({when})', 'flyer_ui', 'email_last', NULL, 'sent {when}', true, 6),
  ('Flyers', 'Flyer email panel: no email on file', 'flyer_ui', 'email_none', NULL, 'no email on file', true, 7),
  ('Flyers', 'Flyer email panel: nobody set up for this flyer', 'flyer_ui', 'email_nobody', NULL, 'Nobody is set up to get this flyer yet.', true, 8)
) AS v(category, label, kind, tier, subject, body, cs, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = v.kind AND m.tier = v.tier);

-- James's to-do now says where the button is.
UPDATE person_todos
   SET body = 'Email Joseph Vazquez and Mike Lopez the youth flyer to give out to schools: ➡ Open, then ✉️ Email (the PNG goes attached).'
 WHERE person_id = 1 AND done_at IS NULL AND link = '#flyers/youth-schools';

COMMIT;
