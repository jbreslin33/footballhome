-- 🥁 Supporters posters (press release + "It always starts with a few people"): evergreen, built to run a long time
-- (James 12/03 "leave out date as we need to keep it live for awhile right?" · "leave out first meeting. instead we
-- need to have singup to see meetings date/time?").  No month, no first-meeting date anywhere in the flow: the card
-- says SIGN UP FOR MEETING DATES & TIMES, the caption and the form's card / thank-you say we'll text the dates.
-- Chattanooga's "this year" → "in 2026".  Cards regenerated.
-- NOTE: the shared Meta form (1453324103082877) still carries the Jan 9 wording; an evergreen form is needed when
-- either of these is built in Meta.
BEGIN;

UPDATE message_templates SET body = replace(replace(body,
  'First meeting: Saturday, January 9, 7 PM, at the Barn, Lighthouse Field, 199 E Erie Ave. Then the second Saturday of every month. Free. Sign up and we''ll text you a reminder.',
  'We meet at the Barn, Lighthouse Field, 199 E Erie Ave. Free. Sign up and we''ll text you the meeting dates and times.'),
  'and this year it won a professional title.',
  'and in 2026 it won a professional title.')
 WHERE kind = 'meta_ad_caption' AND tier IN ('supporters-release', 'supporters-started-small');

UPDATE message_templates SET subject = 'Join the supporters'' group',
       body = 'Your name, email and number, and we''ll text you the meeting dates and times. Free.'
 WHERE kind = 'meta_context_card' AND tier IN ('supporters-release', 'supporters-started-small');

UPDATE message_templates SET subject = 'Thank you.',
       body = 'We''ll text you the next meeting date and time. The Barn, Lighthouse Field, 199 E Erie Ave. Bring a friend.'
 WHERE kind = 'meta_thank_you' AND tier IN ('supporters-release', 'supporters-started-small');

COMMIT;
