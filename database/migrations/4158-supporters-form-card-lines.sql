-- 🥁 Supporters' lead form intro card: Meta's LIST_STYLE caps each bullet at 80 characters ("(#100) Each bullet
-- point should be under 80 characters long", 11/30 build) — the 93-character line split in two.  Same words.
UPDATE message_templates SET body = 'Free for founding members.
Your name, email and number.
We''ll text you when and where we first meet, before the season.', updated_at = now()
 WHERE kind = 'meta_context_card' AND tier = 'supporters';
