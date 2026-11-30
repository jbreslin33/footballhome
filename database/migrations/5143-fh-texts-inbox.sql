-- 5143 — 📱 FH Texts: every text to the club number (215) 769-9197 lands on the to-do list and on
-- one page with all of the FH number's texts (owner 2026-11-30: "if someone texts it i need to see
-- it in todo at top right? and take me to a page with all fh messages right?").
--
--   sms_messages (mig 540)   already logs every text in (Twilio webhook) and out (TwilioService)
--   fh_sms_inbound_todo()    AFTER INSERT trigger: an incoming text that is not a keyword
--                            (STOP/START/HELP) → a ✅ person_todos row in "📱 Texts to answer"
--                            for everyone in sms_reply_forward_to (today James), link
--                            #fh-texts/<10 digits> = that conversation on the page
--   menu_pages fh-texts      👥 People → 📱 FH Texts (admins), the page (screens/fh-texts.js,
--                            GET /api/fh-texts)
--   message_templates        fh_texts/* = the to-do line and the page's words
-- The texts forwarded to James's phone (mig 649) keep going too.
BEGIN;

INSERT INTO message_templates (category, label, kind, tier, subject, body, client_side, sort_order)
SELECT v.category, v.label, v.kind, v.tier, NULL, v.body, v.cs, v.so FROM (VALUES
  ('FH Texts', 'To-do for a text to the FH number ({from}, {body})', 'fh_texts', 'todo',
   '📱 Text to the FH number from {from}: "{body}"', false, 1),
  ('FH Texts', 'Page: intro', 'fh_texts', 'intro',
   'Every text to and from the FH number {number}. A text in also lands on your to-do list.', true, 2),
  ('FH Texts', 'Page: pill all', 'fh_texts', 'pill_all', 'All', true, 3),
  ('FH Texts', 'Page: pill texts in', 'fh_texts', 'pill_in', 'Texted us', true, 4),
  ('FH Texts', 'Page: empty', 'fh_texts', 'empty', 'No texts yet.', true, 5),
  ('FH Texts', 'Page: in label', 'fh_texts', 'in', 'them', true, 6),
  ('FH Texts', 'Page: out label', 'fh_texts', 'out', 'FH', true, 7)
) AS v(category, label, kind, tier, body, cs, so)
 WHERE NOT EXISTS (SELECT 1 FROM message_templates m WHERE m.kind = v.kind AND m.tier = v.tier);

CREATE OR REPLACE FUNCTION fh_sms_inbound_todo() RETURNS trigger LANGUAGE plpgsql AS $$
DECLARE
    v_digits text := right(regexp_replace(COALESCE(NEW.from_number, ''), '[^0-9]', '', 'g'), 10);
    v_from   text;
    v_line   text;
BEGIN
    IF NEW.direction <> 'in' OR NEW.opt_out_type IS NOT NULL THEN RETURN NEW; END IF;
    SELECT NULLIF(btrim(COALESCE(p.first_name, '') || ' ' || COALESCE(p.last_name, '')), '')
      INTO v_from FROM persons p WHERE p.id = NEW.person_id;
    IF v_from IS NULL THEN
        v_from := CASE WHEN length(v_digits) = 10
                       THEN '(' || substr(v_digits, 1, 3) || ') ' || substr(v_digits, 4, 3) || '-' || substr(v_digits, 7)
                       ELSE COALESCE(NEW.from_number, '?') END;
    END IF;
    SELECT replace(replace(m.body, '{from}', v_from), '{body}',
                   CASE WHEN length(COALESCE(NEW.body, '')) > 140 THEN left(NEW.body, 140) || '…' ELSE COALESCE(NEW.body, '') END)
      INTO v_line FROM message_templates m WHERE m.kind = 'fh_texts' AND m.tier = 'todo' LIMIT 1;
    IF v_line IS NULL THEN RETURN NEW; END IF;
    INSERT INTO person_todos (person_id, body, category_id, link)
    SELECT f.person_id, v_line,
           (SELECT id FROM todo_categories WHERE name = 'Texts to answer' LIMIT 1),
           '#fh-texts/' || v_digits
      FROM sms_reply_forward_to f
     WHERE f.person_id IS DISTINCT FROM NEW.person_id;   -- a forward recipient texting in is not a to-do
    RETURN NEW;
END $$;

DROP TRIGGER IF EXISTS sms_messages_inbound_todo ON sms_messages;
CREATE TRIGGER sms_messages_inbound_todo AFTER INSERT ON sms_messages
    FOR EACH ROW EXECUTE FUNCTION fh_sms_inbound_todo();

INSERT INTO menu_pages (code, group_code, label, icon, audience, sort_order, screens)
SELECT 'fh-texts', 'people', 'FH Texts', '📱', 'admin',
       COALESCE((SELECT sort_order FROM menu_pages WHERE code = 'texts'), 50) + 1, ARRAY['fh-texts']
 WHERE NOT EXISTS (SELECT 1 FROM menu_pages WHERE code = 'fh-texts');

COMMIT;
